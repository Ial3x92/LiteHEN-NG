/* Copyright (C) 2025 OnionHEN / LightningMods — OnPress misc (kstuff, account, credits) */
/* Modifications (C) 2026 LiteHEN / Ial3x92 */
#include "onpress.hpp"
#include "account_activator.h"
#include "progress_dialog.hpp"
#include "litehen_cjson.hpp"

#include <cstring>
#include <pthread.h>
#include <string>
#include <unistd.h>

OnPressResult onpress_kstuff_autoload(OnPressContext &ctx) {
  const bool enabled = value_as_int(ctx);
  if (enabled == g_settings.kstuff_autoload)
    return OnPressResult::EarlyReturn;

  g_settings.kstuff_autoload = enabled;
  if (enabled) {
    unlink("/user/data/LiteHEN/no_kstuff");
    unlink("/data/LiteHEN/no_kstuff");
    notify("notify.kstuff.next_boot_on");
  } else {
    touch_file("/user/data/LiteHEN/no_kstuff");
    touch_file("/data/LiteHEN/no_kstuff");
    notify("notify.kstuff.next_boot_off");
  }
  return OnPressResult::Handled;
}

static OnPressResult id_download_cheats(OnPressContext &ctx) {
  ctx.dirty = false;
  std::string reply;
  if (!IPC_Client::getInstance(true).DownloadCheats(nullptr, nullptr, reply)) {
    notify("notify.cheats.sync.error", "ipc");
    return OnPressResult::Consumed;
  }
  litehen_cjson::Root response(reply);
  const char *state = response && cJSON_IsObject(response.get())
                          ? litehen_cjson::string_item(response.get(), "state")
                          : nullptr;
  if (!state) {
    notify("notify.cheats.sync.error", "ipc_response");
    return OnPressResult::Consumed;
  }
  const int task_id = litehen_cjson::int_item(response.get(), "task_id", 0);
  if (std::strcmp(state, "already_running") == 0) {
    notify("notify.cheats.sync.busy");
  }
  /* Button confirmation has completed before this handler runs. */
  cheat_progress_show(task_id > 0 ? static_cast<uint32_t>(task_id) : 0);
  if (!cheat_progress_open_page()) {
    notify("notify.cheats.sync.error", "navigation");
  }
  return OnPressResult::Consumed;
}

/* Scarica solo i trucchi del gioco aperto (mai l'intera raccolta). Gira su un
 * thread proprio: la rete può richiedere qualche secondo e la UI non deve
 * bloccarsi. */
struct GameCheatsJob {
  std::string tid;
  std::string ver;
};

static void *game_cheats_job_thread(void *arg) {
  GameCheatsJob *job = static_cast<GameCheatsJob *>(arg);
  notify("notify.cheats.game.start", job->tid.c_str());
  std::string reply;
  if (!IPC_Client::getInstance(true).DownloadGameCheats(job->tid, job->ver,
                                                         reply)) {
    /* La risposta di errore del servizio contiene comunque lo stato. */
    if (reply.empty()) {
      notify("notify.cheats.game.error", "ipc");
      delete job;
      return nullptr;
    }
  }
  litehen_cjson::Root response(reply);
  const char *state = response && cJSON_IsObject(response.get())
                          ? litehen_cjson::string_item(response.get(), "state")
                          : nullptr;
  if (!state) {
    notify("notify.cheats.game.error", "ipc_response");
  } else if (std::strcmp(state, "ok") == 0) {
    const int files = litehen_cjson::int_item(response.get(), "files", 0);
    notify("notify.cheats.game.ok", job->tid.c_str(), files);
  } else if (std::strcmp(state, "not_found") == 0) {
    notify("notify.cheats.game.not_found", job->tid.c_str(), job->ver.c_str());
  } else {
    notify("notify.cheats.game.error", state);
  }
  delete job;
  return nullptr;
}

static OnPressResult id_cheats_get_game(OnPressContext &ctx) {
  ctx.dirty = false;
  if (g_ui.running_tid.empty()) {
    notify("notify.cheats.game_not_running");
    return OnPressResult::Consumed;
  }
  std::string ver;
  if (!IPC_Client::getInstance(true).GameVerFromTid(g_ui.running_tid, ver) ||
      ver.empty()) {
    notify("notify.cheats.game.error", "version");
    return OnPressResult::Consumed;
  }
  auto *job = new GameCheatsJob{g_ui.running_tid, ver};
  pthread_t thr;
  if (pthread_create(&thr, nullptr, game_cheats_job_thread, job) != 0) {
    delete job;
    notify("notify.cheats.game.error", "thread");
    return OnPressResult::Consumed;
  }
  pthread_detach(thr);
  return OnPressResult::Consumed;
}

/* Elimina i file dei trucchi del gioco aperto (solo quel gioco e versione).
 * La conferma OK/Annulla e' gia' stata data prima che il gestore parta. */
static OnPressResult id_cheats_delete_game(OnPressContext &ctx) {
  ctx.dirty = false;
  if (g_ui.running_tid.empty()) {
    notify("notify.cheats.game_not_running");
    return OnPressResult::Consumed;
  }
  std::string ver;
  if (!IPC_Client::getInstance(true).GameVerFromTid(g_ui.running_tid, ver) ||
      ver.empty()) {
    notify("notify.cheats.game.error", "version");
    return OnPressResult::Consumed;
  }
  std::string reply;
  if (!IPC_Client::getInstance(true).DeleteGameCheats(g_ui.running_tid, ver,
                                                       reply) &&
      reply.empty()) {
    notify("notify.cheats.game.error", "ipc");
    return OnPressResult::Consumed;
  }
  litehen_cjson::Root response(reply);
  const char *state = response && cJSON_IsObject(response.get())
                          ? litehen_cjson::string_item(response.get(), "state")
                          : nullptr;
  if (!state || std::strcmp(state, "ok") != 0) {
    notify("notify.cheats.game.error", state ? state : "ipc_response");
    return OnPressResult::Consumed;
  }
  const int files = litehen_cjson::int_item(response.get(), "files", 0);
  if (files > 0) {
    notify("notify.cheats.game.deleted", g_ui.running_tid.c_str(), files);
  } else {
    notify("notify.cheats.game.delete_none", g_ui.running_tid.c_str(),
           ver.c_str());
  }
  return OnPressResult::Consumed;
}

OnPressResult onpress_delete_kstuff(OnPressContext &ctx) {
  (void)ctx;
  unlink("/user/data/LiteHEN/kstuff.elf");
  notify("notify.kstuff.deleted");
  return OnPressResult::Handled;
}

static OnPressResult id_activate_account(OnPressContext &ctx) {
  ctx.dirty = false;
  Activator activator(true);
  if (!activator.Valid()) {
    notify("notify.account.invalid");
    return OnPressResult::Consumed;
  }
  if (!activator.IsNotActivated()) {
    notify("notify.account.already");
    return OnPressResult::Consumed;
  }
  if (!activator.Activate()) {
    notify("notify.account.failed");
    return OnPressResult::Consumed;
  }
  notify("notify.account.activated");
  return OnPressResult::Consumed;
}

static OnPressResult id_lm_test(OnPressContext &ctx) {
  (void)ctx;
  LOG_DEBUG("LM's Test Button Pressed");
  return OnPressResult::Handled;
}

static OnPressResult id_litehen_credits(OnPressContext &ctx) {
  (void)ctx;
  return OnPressResult::EarlyReturn;
}

/* LiteHEN addition: exposes onionHEN's BREW_SHUTDOWN_STACK teardown as a
 * toolbox button. The teardown mechanism itself (BREW_SHUTDOWN_STACK /
 * ShutdownStack, daemon-side) is inherited from onionHEN; LiteHEN only adds
 * this OnPress handler and the matching Toolbox XML button.
 *
 * Smonta tutto lo stack userland di LiteHEN senza riavviare la console
 * (BREW_SHUTDOWN_STACK -> cmd_shutdown_litehen_stack nel daemon "crit",
 * non "util": stessa distinzione di ForceKillPID/Remount/CopyFile). La
 * conferma OK/Annulla e' gia' stata data prima che il gestore parta.
 * Da qui in poi util, il loader privato e questa stessa ShellUI vengono
 * terminati e la ShellUI riparte da sola: non ha senso notificare un
 * esito, il processo che mostrerebbe la notifica sta per sparire. */
static OnPressResult id_shutdown_stack(OnPressContext &ctx) {
  ctx.dirty = false;
  IPC_Client::getInstance(false).ShutdownStack();
  return OnPressResult::Consumed;
}

static OnPressResult id_presentation_card(OnPressContext &ctx) {
  // Author and donator cards in the dynamic Toolbox XML are display-only.
  ctx.dirty = false;
  return OnPressResult::Consumed;
}

static const OnPressExactEntry kRootExact[] = {
    {"id_download_cheats", id_download_cheats},
    {"id_cheats_get_game", id_cheats_get_game},
    {"id_cheats_delete_game", id_cheats_delete_game},
    {"id_lm_test", id_lm_test},
    {"id_litehen_credits", id_litehen_credits},
    {"id_shutdown_stack", id_shutdown_stack},
    {"id_author_0xp0co", id_presentation_card},
    {"id_donator_aglx", id_presentation_card},
    {"id_donator_ljf", id_presentation_card},
    {"id_donator_szx", id_presentation_card},
};

const OnPressExactEntry *onpress_misc_root_exact(size_t *count) {
  *count = sizeof(kRootExact) / sizeof(kRootExact[0]);
  return kRootExact;
}

static const OnPressExactEntry kAccountExact[] = {
    {"id_activate_account", id_activate_account},
};

const OnPressExactEntry *onpress_account_exact(size_t *count) {
  *count = sizeof(kAccountExact) / sizeof(kAccountExact[0]);
  return kAccountExact;
}
