/* Copyright (C) 2025 OnionHEN / LightningMods — P0 split. */
/* Modifications (C) 2026 LiteHEN / Ial3x92 */

#include "hooked_funcs.hpp"

#include <litehen/platform.h>
#include <string>

void ReloadApp(MonoString *str) {
  std::string tid = mono_string_to_utf8(str);
  LOG_DEBUG("Reloading %s scenes", tid.c_str());
  notify("notify.app.reload_scenes", tid.c_str());
  Orig_ReloadApp(str);
}
