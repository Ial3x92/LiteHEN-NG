/* Copyright (C) 2025 LiteHEN / LightningMods — OnPress SPRX modules */

#include "onpress.hpp"
#include <string>
#include "shellui_state.hpp"

#include <pthread.h>

namespace {

struct SprxJob {
  std::string path;
  bool unload;
};

static void *sprx_job_thread(void *arg) {
  SprxJob *job = static_cast<SprxJob *>(arg);
  const bool done =
      IPC_Client::getInstance(false).LoadSprx(job->path, job->unload);
  /* Notifications are sent by the daemon; the ShellUI only logs failures
   * that the IPC layer itself could not deliver. */
  /* The daemon already sends its own notification (no_game, bad_path,
   * load_failed).  Only log here; no duplicate toast. */
  (void)done;
  delete job;
  return nullptr;
}

static OnPressResult prefix_id_sprx(OnPressContext &ctx) {
  if (ctx.id.rfind("id_sprx_", 0) != 0)
    return OnPressResult::NotMine;

  LOG_INFO("SPRX toggle: id=%s value=%s entries=%zu", ctx.id.c_str(),
           ctx.value.c_str(), g_ui.sprx_list.size());

  for (const auto &entry : g_ui.sprx_list) {
    if (entry.id != ctx.id)
      continue;

    const bool want_on = atol(ctx.value.c_str()) != 0;
    pthread_t thr;
    auto *job = new SprxJob{entry.path, !want_on};
    if (pthread_create(&thr, nullptr, sprx_job_thread, job) == 0) {
      pthread_detach(thr);
    } else {
      delete job;
      notify("notify.sprx.ipc_failed");
    }
    break;
  }
  return OnPressResult::Consumed;
}

} // namespace

static const OnPressPrefixEntry kSprxPrefix[] = {
    {"id_sprx_", prefix_id_sprx},
};

const OnPressPrefixEntry *onpress_sprx_prefix(size_t *count) {
  *count = sizeof(kSprxPrefix) / sizeof(kSprxPrefix[0]);
  return kSprxPrefix;
}
