/* Copyright (C) 2025 LiteHEN / LightningMods

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.  */

#include "pkg_queue.hpp"
#include <string>
#include <algorithm>

#include "hooked_funcs.hpp"
#include "pkg_installer.hpp"

#include <litehen/log.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <pthread.h>
#include <unordered_map>
#include <unistd.h>

namespace {

struct PkgJob {
  std::string system_path;
  std::string shellui_path;
  std::string name;
};

std::mutex g_queue_mutex;
std::condition_variable g_queue_cv;
std::deque<PkgJob> g_queue;
bool g_worker_started = false;

/* The duplicate check used to only look at g_queue, which drops the front
 * job as soon as install_pkg_file() returns -- and install_by_package()
 * itself only registers the task and returns almost immediately, well
 * before the real transfer/install is anywhere near done (see this queue's
 * own header comment). So the window where a repeat press was actually
 * caught was a few hundred ms at most: press the same row again a couple
 * of seconds later, while AppInstUtil is still genuinely installing it,
 * and the job was already gone from g_queue -- nothing stopped a second
 * install_by_package() for the same content, which is exactly what made
 * the install appear to restart from zero on a second press.
 *
 * There's no safe way to ask AppInstUtil when a given install is actually
 * finished (get_install_status()'s own doc comment covers why -- kernel
 * panic on hardware), so this can't be precise. What it can do is keep
 * treating a system_path as "busy" for a fixed cooldown after its
 * install_by_package() call actually starts, independent of queue
 * occupancy. 20s is sized for the "did my press even register?" reflex
 * double-press this bug report is actually about, not as an estimate of
 * how long a real install takes -- it does NOT guard against pressing the
 * same PKG again later while it's still genuinely installing (there's no
 * safe way to know that, see above); that case still restarts it. */
constexpr std::chrono::seconds kInFlightCooldown{20};

std::unordered_map<std::string, std::chrono::steady_clock::time_point> g_recently_started;

bool is_in_flight_locked(const std::string &system_path) {
  const auto it = g_recently_started.find(system_path);
  if (it == g_recently_started.end())
    return false;
  return std::chrono::steady_clock::now() - it->second < kInFlightCooldown;
}

/* Deliberately NOT polling sceAppInstUtilGetInstallStatus() here: that is a
 * real native call into AppInstUtil, and the status struct we'd have to
 * hand it (AppInstallStatusInstalled in pkg_installer.cpp) is a guessed
 * layout taken from nexHEN's own sdk_defs.h, never independently verified
 * against LiteHEN's own PS5 build -- calling it caused a kernel panic on
 * hardware the first time this queue tried it. The system's own
 * notifications and Downloads list already tell the user when a PKG is
 * actually done or has failed, so this queue only needs to keep
 * install_by_package() calls from two PKGs ever overlapping; it doesn't
 * need to know for itself when one has truly finished. */
void run_one(const PkgJob &job) {
  const PkgInstallerResult result =
      install_pkg_file(job.system_path, job.shellui_path, job.name);

  if (!result.started)
    notify("notify.pkg_installer.failed_fmt", result.name.c_str(), result.stage.c_str(),
           static_cast<unsigned>(result.error_code));
}

/* Not a fix for the hard one-active-install limitation confirmed on hardware
 * (waiting even 10s there still needed a manual pause) -- that's accepted as
 * out of scope for now (see run_one()'s comment above). This is just a
 * little safety margin for the lighter case where AppInstUtil's own
 * internal bookkeeping for the previous call may not have settled yet
 * (e.g. a small/fast PKG): spacing consecutive install_by_package() calls
 * by a few seconds is the one timing that's actually been confirmed safe on
 * hardware this session. Plain usleep() -- no native AppInstUtil call, so no
 * repeat of the GetInstallStatus kernel panic risk. */
constexpr unsigned kInterInstallDelayUs = 3000000;

void *worker_main(void *) {
  bool first_job = true;

  for (;;) {
    PkgJob job;
    {
      std::unique_lock<std::mutex> lock(g_queue_mutex);
      g_queue_cv.wait(lock, [] { return !g_queue.empty(); });
      /* Keep the job at the front of the queue (not popped yet) while it
       * installs, so a job pushed meanwhile can tell there's already
       * something ahead of it (see enqueue_pkg_install()). */
      job = g_queue.front();
    }

    if (!first_job)
      usleep(kInterInstallDelayUs);
    first_job = false;

    {
      /* Mark it in-flight right before the real install_by_package() call,
       * not at enqueue time -- for a job that waited behind others this is
       * when it's actually about to start, which is what the cooldown is
       * meant to measure from. */
      std::lock_guard<std::mutex> lock(g_queue_mutex);
      g_recently_started[job.system_path] = std::chrono::steady_clock::now();
    }

    run_one(job);

    {
      std::lock_guard<std::mutex> lock(g_queue_mutex);
      if (!g_queue.empty())
        g_queue.pop_front();
    }
  }
  return nullptr;
}

} // namespace

void enqueue_pkg_install(const std::string &system_path, const std::string &shellui_path,
                         const std::string &name) {
  bool already_has_one_ahead = false;
  bool duplicate = false;

  {
    std::lock_guard<std::mutex> lock(g_queue_mutex);

    /* Repeated presses on the same PKG (double/triple-tap) used to queue a
     * second install_by_package() call for content that was already queued
     * or actively installing -- AppInstUtil would error out on the repeat
     * (duplicate task), even though the first press was already handling
     * it. Matched by system_path: same file, same content, regardless of
     * how many times it's pressed while already waiting or installing. */
    for (const PkgJob &job : g_queue) {
      if (job.system_path == system_path) {
        duplicate = true;
        break;
      }
    }

    /* The queue-membership check above only catches a repeat press while
     * the job is still sitting in g_queue -- which ends as soon as
     * install_by_package() returns, seconds (or more) before the real
     * install is actually done. This is what actually caught the reported
     * "pressing it again restarts the install" case: still treat it as
     * busy for a while after it genuinely started, not just while queued. */
    if (!duplicate && is_in_flight_locked(system_path))
      duplicate = true;

    if (duplicate) {
      // Nothing to start/stop here -- just skip the push below.
    } else {
      g_queue.push_back({system_path, shellui_path, name});
      already_has_one_ahead = g_queue.size() > 1;

      if (!g_worker_started) {
        pthread_t thread;
        if (pthread_create(&thread, nullptr, worker_main, nullptr) == 0) {
          pthread_detach(thread);
          g_worker_started = true;
        } else {
          LOG_ERROR("pkg_queue: could not start the worker thread");
          g_queue.pop_back();
          return;
        }
      }
    }
  }

  if (duplicate) {
    notify("notify.pkg_installer.already_queued_fmt", name.c_str());
    return;
  }

  g_queue_cv.notify_one();

  if (already_has_one_ahead)
    notify("notify.pkg_installer.queued_fmt", name.c_str());
}
