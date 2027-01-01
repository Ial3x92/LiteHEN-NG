/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92:
 * - Settle gate on the recovery path (kShellSettleMs): after the sprx gate,
 *   require SceShellUI to survive a short stability window (no newer exec,
 *   still alive) before re-injecting. Injecting into a still-churning shell
 *   was a kernel-panic source.
 * - Reactive waits: the sprx and settle polls abort immediately when the
 *   target pid dies or a newer exec supersedes them, instead of stalling the
 *   full timeout.
 * - Retry hand-off: if the first immediate inject fails it is passed to the
 *   rest worker (retry + settle) instead of giving up, so the toolbox comes
 *   back once the shell is calm.
 *
 * Toolbox injection for explicit commands and SceShellUI lifecycle recovery.
 */

#include "daemon_ops.hpp"
#include "daemon_power_state.hpp"
#include "toolbox_injection.hpp"
#include <litehen/platform.h>
#include <litehen/proc_query.h>
#include <litehen/ready.h>
#include <ps5/kernel.h>
#include <atomic>
#include <cstdint>
#include <pthread.h>
#include <unistd.h>

extern "C" {
bool Inject_Toolbox(int pid, uint8_t *elf);
extern uint8_t shellui_elf_start[];
}

namespace {

litehen::ToolboxInject g_toolbox_inject;
std::atomic<pid_t> g_last_shellui{0};
std::atomic<uint32_t> g_rest_gen{0};

struct RestInjectJob {
  pid_t exec_pid;
  pid_t previous_pid;
  uint32_t gen;
};

pid_t toolbox_live_pid() {
  return static_cast<pid_t>(get_shellui_pid());
}

bool toolbox_already_ready(pid_t pid) {
  return pid > 0 && g_toolbox_inject.is_ready_for(pid);
}

void toolbox_remember_pid(pid_t pid) {
  if (pid > 1) {
    g_last_shellui.store(pid, std::memory_order_release);
  }
}

/*
 * Same gate kstuff uses before touching a just-exec'd NPXS40087: userland
 * libs are mapped.  Each name is 60 x 500ms (ps5-kstuff-ldr/src/shellui_patch.c).
 * Poll is on a known pid inside the rest worker, not a process scanner.
 */
constexpr const char *kShellUiReadySprx[] = {
    "libSceNpTrophy.sprx",
    "libSceNpTrophy2.sprx",
};
constexpr useconds_t kSprxPollUs = 500 * 1000;
constexpr int kSprxPollMax = 60;

/*
 * After the sprx gate, require SceShellUI to survive a short settle window
 * without being superseded before injecting. At (cold) boot the shell can
 * relaunch several times in a row (pid churn); injecting one that is about to
 * be replaced fails (attach ECHILD / ELF load) and produced a burst of
 * "system software error" popups + a long recovery. Waiting the churn out lets
 * us inject once into a stable shell. A gen change (newer exec) or the pid
 * dying aborts the wait immediately, so a churning shell costs nothing here --
 * only a genuinely stable fresh shell waits the full window. ~10s, in the same
 * ballpark as nexHEN's shell_settled() (GPLv3).
 */
constexpr int kShellSettleMs = 10000;
constexpr int kShellSettlePollMs = 500;

constexpr int kRestRetryMax = 4;
constexpr useconds_t kRestRetryDelayUs[] = {
    500 * 1000,
    1000 * 1000,
    2000 * 1000,
};

bool toolbox_sprx_loaded(pid_t pid, const char *name) {
  uint32_t handle = static_cast<uint32_t>(-1);
  return kernel_dynlib_handle(pid, name, &handle) == 0 &&
         handle != static_cast<uint32_t>(-1);
}

bool toolbox_wait_one_sprx(pid_t pid, uint32_t gen, const char *name) {
  for (int i = 0; i < kSprxPollMax; ++i) {
    if (g_rest_gen.load(std::memory_order_acquire) != gen) {
      LOG_DEBUG("rest: sprx wait superseded gen=%u pid=%d name=%s", gen,
                static_cast<int>(pid), name);
      return false;
    }
    if (!isProcessAlive(pid)) {
      LOG_DEBUG("rest: sprx wait pid=%d died at try=%d name=%s",
                static_cast<int>(pid), i, name);
      return false;
    }
    if (toolbox_sprx_loaded(pid, name)) {
      LOG_DEBUG("rest: %s loaded pid=%d after %d ms", name,
                static_cast<int>(pid), i * 500);
      return true;
    }
    usleep(kSprxPollUs);
  }
  LOG_DEBUG("rest: %s still missing pid=%d after %d ms", name,
            static_cast<int>(pid), kSprxPollMax * 500);
  return false;
}



bool toolbox_wait_shellui_sprx(pid_t pid, uint32_t gen) {
  for (const char *name : kShellUiReadySprx) {
    if (!toolbox_wait_one_sprx(pid, gen, name)) {
      return false;
    }
  }
  return true;
}

void toolbox_wait_kstuff() {
  if (!litehen_ready_wait(LITEHEN_READY_KSTUFF, /*timeout_ms=*/5000,
                        /*poll_ms=*/200))
    sleep(1);
}

void toolbox_notify_outcome(const litehen::ToolboxInjectionOutcome &outcome) {
  switch (outcome.result) {
  case litehen::ToolboxInjectionResult::AlreadyReady:
    LOG_WARN("Toolbox already active in SceShellUI pid=%d",
             static_cast<int>(outcome.pid));
    LOG_DEBUG("rest: skip inject, ready marker matches pid=%d",
              static_cast<int>(outcome.pid));
    break;
  case litehen::ToolboxInjectionResult::Injected:
    LOG_INFO("Toolbox online for SceShellUI pid=%d (ready protocol)",
             static_cast<int>(outcome.pid));
    LOG_DEBUG("rest: ensure Injected pid=%d", static_cast<int>(outcome.pid));
    break;
  case litehen::ToolboxInjectionResult::TargetNotFound:
    LOG_DEBUG("rest: ensure TargetNotFound");
    break;
  case litehen::ToolboxInjectionResult::InjectFailed:
    LOG_DEBUG("rest: ensure InjectFailed pid=%d",
              static_cast<int>(outcome.pid));
    break;
  case litehen::ToolboxInjectionResult::ReadyTimeout:
    LOG_DEBUG("rest: ensure ReadyTimeout pid=%d",
              static_cast<int>(outcome.pid));
    break;
  case litehen::ToolboxInjectionResult::TargetChanged:
    LOG_DEBUG("rest: ensure TargetChanged pid=%d",
              static_cast<int>(outcome.pid));
    break;
  }
}

bool toolbox_inject_immediate(pid_t expected_pid = 0) {
  const pid_t observed_pid = expected_pid > 1 ? expected_pid : toolbox_live_pid();
  LOG_DEBUG("rest: cmd_enable_toolbox shellui_pid=%d",
            static_cast<int>(observed_pid));
  if (toolbox_already_ready(observed_pid)) {
    toolbox_remember_pid(observed_pid);
    toolbox_notify_outcome({litehen::ToolboxInjectionResult::AlreadyReady,
                            observed_pid});
    return true;
  }

  toolbox_wait_kstuff();
  LOG_INFO("Activating toolbox...");

  // 1️⃣ PRIMA INIEZIONE: Carica l'interfaccia grafica originale ereditata di LiteHEN
  const litehen::ToolboxInjectionOutcome outcome = g_toolbox_inject.inject(
      []() -> pid_t { return toolbox_live_pid(); },
      [](pid_t pid) -> bool {
        LOG_DEBUG("Injecting toolbox UI into SceShellUI pid=%d",
                  static_cast<int>(pid));
        return Inject_Toolbox(static_cast<int>(pid), shellui_elf_start);
      },
      /*timeout_ms=*/45 * 1000, /*poll_ms=*/250, expected_pid);

  // A53 FAST non viene piu' caricato da qui (seconda iniezione disattivata).

  toolbox_remember_pid(outcome.pid);
  toolbox_notify_outcome(outcome);
  return outcome.ready();
}

bool toolbox_inject_rest(pid_t exec_pid, pid_t previous_pid, uint32_t gen) {
  LOG_DEBUG("rest: SysCore EXEC shellui pid=%d previous=%d gen=%u",
            static_cast<int>(exec_pid), static_cast<int>(previous_pid), gen);
  LOG_DEBUG("rest: shellui pid %d -> %d, wait trophy sprx",
            static_cast<int>(previous_pid), static_cast<int>(exec_pid));
  if (!toolbox_wait_shellui_sprx(exec_pid, gen)) {
    LOG_DEBUG("rest: skip inject, pid=%d not ready for ELF load",
              static_cast<int>(exec_pid));
    return false;
  }
  if (g_rest_gen.load(std::memory_order_acquire) != gen) {
    LOG_DEBUG("rest: inject superseded after sprx wait gen=%u pid=%d", gen,
              static_cast<int>(exec_pid));
    return false;
  }
  /* Settle gate: let the shell prove it is stable (no newer exec, still alive)
   * before we inject, so we stop chasing shells that relaunch during boot. */
  for (int waited_ms = 0; waited_ms < kShellSettleMs;
       waited_ms += kShellSettlePollMs) {
    if (g_rest_gen.load(std::memory_order_acquire) != gen) {
      LOG_DEBUG("rest: settle superseded gen=%u pid=%d", gen,
                static_cast<int>(exec_pid));
      return false;
    }
    if (!isProcessAlive(exec_pid)) {
      LOG_DEBUG("rest: settle pid=%d died before stable", static_cast<int>(exec_pid));
      return false;
    }
    usleep(static_cast<useconds_t>(kShellSettlePollMs) * 1000);
  }
  if (g_rest_gen.load(std::memory_order_acquire) != gen) {
    LOG_DEBUG("rest: settle superseded (final) gen=%u pid=%d", gen,
              static_cast<int>(exec_pid));
    return false;
  }
  return toolbox_inject_immediate(exec_pid);
}

void *toolbox_rest_worker(void *arg) {
  RestInjectJob job = *static_cast<RestInjectJob *>(arg);
  delete static_cast<RestInjectJob *>(arg);
  for (int attempt = 0; attempt < kRestRetryMax; ++attempt) {
    if (g_rest_gen.load(std::memory_order_acquire) != job.gen) {
      LOG_DEBUG("rest: inject retry superseded gen=%u", job.gen);
      break;
    }
    pid_t target = job.exec_pid;
    if (target <= 1) {
      for (int resolve_try = 0; resolve_try < 30 && target <= 1;
           ++resolve_try) {
        target = toolbox_live_pid();
        if (target <= 1) {
          usleep(1000 * 1000);
        }
      }
    }
    if (target > 1 && toolbox_inject_rest(target, job.previous_pid, job.gen)) {
      toolbox_remember_pid(target);
      return nullptr;
    }
    if (attempt + 1 < kRestRetryMax) {
      LOG_DEBUG("rest: inject retry=%d/%d target=%d", attempt + 1,
                kRestRetryMax - 1, static_cast<int>(target));
      usleep(kRestRetryDelayUs[attempt]);
    }
  }
  LOG_WARN("rest: toolbox recovery exhausted gen=%u requested_pid=%d", job.gen,
           static_cast<int>(job.exec_pid));
  return nullptr;
}

void start_rest_inject(pid_t exec_pid) {
  if (exec_pid > 1 && daemon_power_state_is_sleeping()) {
    toolbox_remember_pid(exec_pid);
    LOG_INFO("rest: defer ShellUI injection during standby pid=%d",
             static_cast<int>(exec_pid));
    return;
  }
  if (exec_pid <= 1 && toolbox_live_pid() <= 1) {
    LOG_DEBUG("rest: no SceShellUI pid yet; compensation worker will retry");
  }
  const pid_t previous = exec_pid > 1
                             ? g_last_shellui.exchange(exec_pid,
                                                       std::memory_order_acq_rel)
                             : g_last_shellui.load(std::memory_order_acquire);
  const uint32_t gen =
      g_rest_gen.fetch_add(1, std::memory_order_acq_rel) + 1;
  auto *job = new RestInjectJob{exec_pid, previous, gen};
  pthread_t thread = nullptr;
  if (pthread_create(&thread, nullptr, toolbox_rest_worker, job) != 0) {
    LOG_ERROR("rest: pthread_create for shellui exec pid=%d failed",
              static_cast<int>(exec_pid));
    delete job;
    (void)toolbox_inject_rest(exec_pid, previous, gen);
    return;
  }
  pthread_detach(thread);
}

} // namespace

void toolbox_on_new_shellui(pid_t pid) {
  /* NOTE_EXEC denotes a new image, even when the kernel reuses the PID. */
  litehen_ready_clear(LITEHEN_READY_TOOLBOX);
  if (daemon_power_state_is_sleeping()) {
    toolbox_remember_pid(pid);
    LOG_INFO("rest: NOTE_EXEC during standby; defer ShellUI injection pid=%d",
             static_cast<int>(pid));
    return;
  }
  start_rest_inject(pid);
}

void toolbox_on_resume() {
  if (daemon_power_state_is_sleeping()) {
    LOG_DEBUG("rest: resume compensation still in standby; defer");
    return;
  }
  const pid_t pid = toolbox_live_pid();
  if (pid <= 1) {
    start_rest_inject(0);
    return;
  }
  if (toolbox_already_ready(pid)) {
    toolbox_remember_pid(pid);
    LOG_DEBUG("rest: resume compensation sees ready toolbox pid=%d",
              static_cast<int>(pid));
    return;
  }
  LOG_INFO("rest: resume compensation scheduling ShellUI pid=%d",
           static_cast<int>(pid));
  start_rest_inject(pid);
}

bool cmd_enable_toolbox() {
  /* Gate the launch path with the SAME sprx readiness check the recovery path
   * uses: injecting before SceShellUI's userland (libSceNpTrophy) is mapped
   * crashed a freshly-(re)started shell (SIGILL "privileged instruction fault",
   * the "system software error" popup) a few seconds after an otherwise clean
   * inject. The wait is reactive: a shell already mapped passes in one poll (no
   * boot delay); a shell still coming up waits for the sprx instead of crashing;
   * a newer exec (gen change) or a dead pid aborts the wait and hands off to the
   * recovery worker. */
  const pid_t launch_pid = toolbox_live_pid();
  if (launch_pid > 1 &&
      !toolbox_wait_shellui_sprx(launch_pid,
                                 g_rest_gen.load(std::memory_order_acquire))) {
    LOG_DEBUG("rest: launch shell pid=%d not ready (sprx); hand off to retry "
              "worker",
              static_cast<int>(launch_pid));
    start_rest_inject(toolbox_live_pid());
    return false;
  }
  if (toolbox_inject_immediate())
    return true;
  /*
   * The initial injection is a single synchronous attempt. If it fails -- e.g.
   * the user is navigating the home and SceShellUI is too busy for the ptrace
   * single-step to finish ("Failed to load ELF") -- there is no later exec
   * event to trigger recovery, so the toolbox would never come up ("non fa piu'
   * nulla"). Hand off to the rest worker, which retries (with the settle gate)
   * and brings the toolbox up once the shell is calm, instead of giving up
   * after one try. The fast path above keeps a normal boot instant.
   */
  LOG_DEBUG("rest: initial inject failed; handing off to retry worker");
  start_rest_inject(toolbox_live_pid());
  return false;
}
