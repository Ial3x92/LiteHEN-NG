/* Copyright (C) 2026 OnionHEN / LightningMods */
/* Modifications (C) 2026 LiteHEN / Ial3x92 */

#include "bootstrap_notify.h"

#include <litehen/log.h>
#include <litehen/notify.h>

#include <stdarg.h>

void bootstrap_notify(const char *text, ...) {
  va_list args;
  va_start(args, text);
  litehen_notify_v(/*show_watermark=*/0, text, args);
  va_end(args);
}

void bootstrap_notify_starting(bool custom_icon_ready) {
  if (!custom_icon_ready) {
    LOG_WARN("Startup icon unavailable; using system notification icon");
    bootstrap_notify("notify.boot.starting");
    return;
  }
  litehen_notify_rich("Benvenuti in LiteHEN", "LiteHEN",
                    "/user/data/LiteHEN/litehen.png", "download",
                    "588193128");
}
