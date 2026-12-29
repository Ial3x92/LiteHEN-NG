/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * ShellUI notify(const char *, ...) — no watermark bool (historical UI API).
 */

#include "hooked_funcs.hpp"
#include "ipc.hpp"
#include <litehen/notify.h>
#include <cstdarg>
#include <cstdio>

void notify(const char *text, ...) {
  va_list args{};
  va_start(args, text);
  // show_watermark ignored by format; still prefixes [LiteHEN] like daemons.
  // Send goes through litehen_notify_set_send trampoline (dlsym pointer safe).
  litehen_notify_v(/*show_watermark=*/0, text, args);
  va_end(args);
  LOG_DEBUG("Notify send returned (litehen_notify path)");
}
