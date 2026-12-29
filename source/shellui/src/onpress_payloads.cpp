/* Copyright (C) 2025 OnionHEN / LightningMods — OnPress payloads / auto-start */
/* Modifications (C) 2026 LiteHEN / Ial3x92 */
#include <litehen/plugin_key.hpp>
#include <string>
#include "onpress.hpp"
#include "shellui_payload_state.hpp"
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

void *load_payload_thread(void *args);

static OnPressResult prefix_id_payload(OnPressContext &ctx) {
  /* Only dynamic entries id_payload_<n> — not the link id_payloads. */
  if (ctx.id.rfind("id_payload_", 0) != 0) {
    return OnPressResult::NotMine;
  }
  if (g_ui.payloads_list.empty()) {
    return OnPressResult::Handled;
  }
  for (auto entry : g_ui.payloads_list) {
    if (entry.id != ctx.id) {
      continue;
    }
    char pbuf[256];
    int pid = (int)shellui_payload_resolve_recorded_pid(entry.tid.c_str(), pbuf,
                                                        sizeof(pbuf));
    if (pid > 1 && atol(ctx.value.c_str()) == 0) {
      LOG_DEBUG("killing recorded payload pid: %d (%s)", pid,
                  entry.tid.c_str());
      IPC_Client::getInstance(false).ForceKillPID(pid);
      unlink(pbuf);
      notify("notify.process.killed", entry.tid.c_str());
      break;
    } else if (pid <= 1 && atol(ctx.value.c_str()) == 1) {
      pthread_t thr;
      LOG_DEBUG("Payload %s not running", entry.tid.c_str());
      auto info = new PayloadEntry(entry);
      pthread_create(&thr, nullptr, load_payload_thread, (void *)info);
    }
  }
  return OnPressResult::Handled;
}

static OnPressResult prefix_id_auto_payload(OnPressContext &ctx) {
  /* Only dynamic entries id_auto_payload_<n> — not a bare list title. */
  if (ctx.id.rfind("id_auto_payload_", 0) != 0) {
    return OnPressResult::NotMine;
  }
  if (g_ui.auto_payloads_list.empty()) {
    return OnPressResult::Handled;
  }
  for (auto entry : g_ui.auto_payloads_list) {
    if (entry.id != ctx.id) {
      continue;
    }
    std::string auto_path = entry.shellui_path + ".auto_start";
    LOG_DEBUG("Auto start path: %s", auto_path.c_str());
    if (if_exists(auto_path.c_str()) && !atol(ctx.value.c_str())) {
      unlink(auto_path.c_str());
    } else if (atol(ctx.value.c_str())) {
      int fd = open(auto_path.c_str(), O_CREAT | O_RDWR, 0777);
      if (fd < 0) {
        notify("notify.payload.autostart_file");
      } else {
        close(fd);
      }
    }
  }
  return OnPressResult::Handled;
}

/* The daemon reply can take a while; keep it off the UI thread so the page
 * does not freeze (same pattern as load_payload_thread). */
/* Start/stop runs on its own thread so the UI never blocks on the IPC call.
 * A .plugin counts as active only when the daemon accepted the launch. It is a
 * separate process (etaHEN style), so it does not depend on the game. */
struct PluginJob {
  std::string path;
  bool stop;
};

static void *plugin_job_thread(void *arg) {
  PluginJob *job = static_cast<PluginJob *>(arg);
  const bool done =
      IPC_Client::getInstance(false).InjectPlugin(job->path, job->stop);
  if (done && job->stop) {
    notify("notify.toolbox.plugin_restart"); /* text: "Plugin fermato" */
  } else if (!done && !job->stop) {
    /* Only a failed start is reported; stopping never shows the error. */
    notify("notify.toolbox.inject_failed");
  }
  delete job;
  return nullptr;
}

static OnPressResult prefix_id_lite_plugin(OnPressContext &ctx) {
  if (ctx.id.rfind("id_lite_plugin_", 0) != 0) {
    return OnPressResult::NotMine;
  }
  LOG_INFO("plugin toggle: id=%s value=%s entries=%zu", ctx.id.c_str(),
           ctx.value.c_str(), g_ui.lite_plugins_list.size());
  for (const auto &entry : g_ui.lite_plugins_list) {
    if (entry.id != ctx.id) {
      continue;
    }
    LOG_INFO("plugin toggle: path=%s", entry.path.c_str());
    /* Same scheme as the payloads: the state is the recorded pid. Off on a
     * running plugin stops it; on on a plugin that is not running starts it. */
    const std::string key = litehen_plugin_key(entry.path);
    const int pid =
        (int)shellui_payload_resolve_recorded_pid(key.c_str(), nullptr, 0);
    const bool want_on = atol(ctx.value.c_str()) != 0;
    if (pid > 1 && want_on)
      break;
    if (pid <= 1 && !want_on)
      break;
    pthread_t thr;
    auto *job = new PluginJob{entry.path, pid > 1 && !want_on};
    if (pthread_create(&thr, nullptr, plugin_job_thread, job) == 0) {
      pthread_detach(thr);
    } else {
      delete job;
      notify("notify.toolbox.inject_failed");
    }
    break;
  }
  return OnPressResult::Handled;
}

static const OnPressPrefixEntry kPrefix[] = {
    {"id_lite_plugin_", prefix_id_lite_plugin},
    {"id_auto_payload_", prefix_id_auto_payload},
    {"id_payload_", prefix_id_payload},
};

const OnPressPrefixEntry *onpress_payloads_prefix(size_t *count) {
  *count = sizeof(kPrefix) / sizeof(kPrefix[0]);
  return kPrefix;
}
