/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * Process-local settings store + dual-path mtime reload gate.
 */

#include "daemon_ops.hpp"
#include "globalconf.hpp"
#include <litehen/platform.h>
#include <litehen/notify_i18n.h>
#include <litehen/settings.hpp>
#include <litehen/log_settings.hpp>

#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

extern "C" int sceSystemServiceParamGetInt(int param_id, int *value);

namespace {

struct ConfigState {
  /** Max mtime of twin paths at last successful store update. */
  time_t last_modified = 0;
  bool ever_loaded = false;
  bool read_failed_notified = false;
};

ConfigState config_state;

bool path_exists(const char *path) {
  struct stat st {};
  return path && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/**
 * True if the file exists but is not usable: empty, unreadable, a
 * partially-written file containing NUL bytes (the old narrow heuristic,
 * kept as a fast first check), OR — the authoritative check — a file that
 * the real settings parser rejects (malformed INI, missing/garbled keys,
 * wrong or missing schema_version, etc.). The NUL-byte check alone missed
 * this last, much more common, class of corruption.
 */
bool is_file_corrupted(const char *path) {
  if (!path || !path_exists(path))
    return false; // missing is not "corrupted"; handled separately

  int fd = open(path, O_RDONLY);
  if (fd < 0)
    return true; // exists but unreadable
  char buf[256];
  ssize_t n = read(fd, buf, sizeof(buf));
  close(fd);
  if (n <= 0)
    return true; // empty or unreadable
  if (std::memchr(buf, '\0', static_cast<size_t>(n)) != nullptr)
    return true;

  litehen::Settings probe{};
  return !litehen::settings_load_file(path, &probe);
}

/** Delete a corrupted config file. */
void recover_corrupted_config(const char *path) {
  LOG_WARN("[Daemon] Config file corrupted, deleting: %s", path);
  unlink(path);
}

} // namespace

litehen::SettingsStore g_settings;

bool LoadSettings(bool force) {
  const litehen::Settings previous = g_settings.snapshot();
  const time_t newest = litehen::settings_config_newest_mtime();

  // Skip disk I/O when neither twin is newer than the last applied snapshot.
  if (!force && config_state.ever_loaded &&
      !litehen::settings_config_is_newer_than(config_state.last_modified)) {
    return true;
  }

  /* Detect and recover corrupted config files before attempting to parse. */
  if (newest != 0) {
    bool recovered = false;
    if (is_file_corrupted(litehen::kConfigPathPrimary)) {
      recover_corrupted_config(litehen::kConfigPathPrimary);
      recovered = true;
    }
    if (is_file_corrupted(litehen::kConfigPathShellui)) {
      recover_corrupted_config(litehen::kConfigPathShellui);
      recovered = true;
    }
    if (recovered) {
      const bool primary_left = path_exists(litehen::kConfigPathPrimary);
      const bool shellui_left = path_exists(litehen::kConfigPathShellui);
      if (!primary_left && !shellui_left) {
        /* Both twins gone: nothing left to recover settings from. */
        LOG_INFO("[Daemon] Corrupted config removed, recreating defaults...");
        litehen::settings_ensure_default();
      } else {
        /* One twin survived the corruption check above. settings_ensure_default()
           would no-op here (it only acts when *neither* twin exists), leaving the
           deleted path missing until the next unrelated settings_save(). Instead,
           resync it now from the surviving twin so both paths come back in sync
           without discarding the user's still-valid settings. */
        LOG_INFO("[Daemon] Corrupted config removed, resyncing from surviving twin...");
        litehen::Settings surviving{};
        if (litehen::settings_load(&surviving)) {
          litehen::settings_save(surviving);
        } else {
          /* Shouldn't happen: the surviving path just passed is_file_corrupted(),
             which already validates it through the real parser. Fall back anyway. */
          litehen::settings_ensure_default();
        }
      }
      litehen_notify(true, "notify.settings.created");
    }
  }

  if (litehen::settings_config_newest_mtime() == 0) {
    LOG_ERROR("[Daemon] Config file not found. Creating default schema...");
    if (litehen::settings_ensure_default()) {
      litehen_notify(true, "notify.settings.created");
    }
  }

  LOG_INFO("[Daemon] Loading Settings from shared schema...");
  litehen::Settings s{};
  const bool from_file = litehen::settings_load(&s);
  if (!from_file && litehen::settings_config_newest_mtime() != 0) {
    if (!config_state.read_failed_notified) {
      litehen_notify(true, "notify.settings.read_failed");
      config_state.read_failed_notified = true;
    }
    LOG_ERROR("[Daemon] Failed to parse settings file");
    return false;
  }
  config_state.read_failed_notified = false;

  if (from_file) {
    LOG_INFO("[Daemon] Reading Settings from %s",
             litehen::settings_last_loaded_path());
  } else {
    LOG_INFO("[Daemon] Using default settings (no config file)");
  }
  LOG_DEBUG("fan_threshold: %d", s.fan_threshold);
  LOG_DEBUG("enable_fan_speed: %d", s.enable_fan_speed ? 1 : 0);

  /* Apply before the rest: a reload that raises the level should take effect
     for the messages that follow it in this same call. */
  const litehen_log_level effective = litehen::apply_log_settings(s);
  if (effective != static_cast<litehen_log_level>(s.log_level)) {
    LOG_WARN("[Daemon] log level '%s' unavailable in this build; using '%s'",
                 litehen_log_level_name(static_cast<litehen_log_level>(s.log_level)),
                 litehen_log_level_name(effective));
  }

  g_settings.store(s);
  app_jailbreak_set_enabled(s.app_jailbreak_enabled);

  /* Immediate apply on config change. fan_maintenance_thread keeps rewriting
     the threshold so firmware cannot silently restore its own curve. */
  if (s.enable_fan_speed) {
    (void)set_fan_threshold(s.fan_threshold);
  } else if (config_state.ever_loaded && previous.enable_fan_speed) {
    (void)restore_automatic_fan();
  }

  int system_language = 1;
  if (s.ui_lang == litehen::kUiLanguageSystem)
    (void)sceSystemServiceParamGetInt(1, &system_language);
  litehen_notify_apply_ui_language(s.ui_lang, system_language);
  config_state.last_modified = litehen::settings_config_newest_mtime();
  config_state.ever_loaded = true;
  return true;
}

void SettingsNoteDiskWritten() {
  config_state.last_modified = litehen::settings_config_newest_mtime();
  config_state.ever_loaded = true;
}
