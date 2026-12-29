/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * Bridges the config schema to the logger.
 *
 * liblitehen_settings deliberately does not depend on liblitehen_platform, so the
 * level constants exist in both. This header is the one place that sees both
 * and is where the two are checked against each other.
 */

#pragma once

#include <litehen/log.h>
#include <litehen/settings.hpp>

namespace litehen {

static_assert(kLogLevelOff == static_cast<int>(LITEHEN_LOG_OFF),
              "config log level drifted from litehen_log_level");
static_assert(kLogLevelError == static_cast<int>(LITEHEN_LOG_ERROR),
              "config log level drifted from litehen_log_level");
static_assert(kLogLevelWarn == static_cast<int>(LITEHEN_LOG_WARN),
              "config log level drifted from litehen_log_level");
static_assert(kLogLevelInfo == static_cast<int>(LITEHEN_LOG_INFO),
              "config log level drifted from litehen_log_level");
static_assert(kLogLevelDebug == static_cast<int>(LITEHEN_LOG_DEBUG),
              "config log level drifted from litehen_log_level");
static_assert(kLogLevelTrace == static_cast<int>(LITEHEN_LOG_TRACE),
              "config log level drifted from litehen_log_level");

/**
 * Apply the configured threshold to the logger.
 *
 * Levels stripped by LITEHEN_LOG_COMPILE_LEVEL cannot be restored here — asking
 * for trace in a release build still yields info — so the effective level is
 * reported back for the caller to log.
 */
inline litehen_log_level apply_log_settings(const Settings &s) {
  litehen_log_level want = static_cast<litehen_log_level>(s.log_level);
  if (want > LITEHEN_LOG_COMPILE_LEVEL) {
    want = static_cast<litehen_log_level>(LITEHEN_LOG_COMPILE_LEVEL);
  }
  litehen_log_set_level(want);
  return want;
}

} // namespace litehen
