/* Copyright (C) 2026 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * Shared /system_tmp namespace for LiteHEN runtime state.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#if defined(LITEHEN_HOST_TEST)
#define LITEHEN_SYSTEM_TMP_ROOT "/tmp/litehen"
#else
#define LITEHEN_SYSTEM_TMP_ROOT "/system_tmp/litehen"
#endif

#define LITEHEN_SYSTEM_TMP_IPC_ROOT LITEHEN_SYSTEM_TMP_ROOT "/ipc"
#define LITEHEN_SYSTEM_TMP_READY_ROOT LITEHEN_SYSTEM_TMP_ROOT "/ready"
#define LITEHEN_SYSTEM_TMP_PID_ROOT LITEHEN_SYSTEM_TMP_ROOT "/pid"

#define LITEHEN_SYSTEM_TMP_CRIT_SOCKET LITEHEN_SYSTEM_TMP_IPC_ROOT "/crit_service"
#define LITEHEN_SYSTEM_TMP_UTIL_SOCKET LITEHEN_SYSTEM_TMP_IPC_ROOT "/util_service"

#define LITEHEN_SYSTEM_TMP_ELFLDR_STATE                                      \
  LITEHEN_SYSTEM_TMP_PID_ROOT "/litehen_elfldr_9020.PID"
#define LITEHEN_SYSTEM_TMP_ELFLDR_BUSY                                       \
  LITEHEN_SYSTEM_TMP_PID_ROOT "/litehen_elfldr_9020.busy"
#define LITEHEN_SYSTEM_TMP_APP_LAUNCHED LITEHEN_SYSTEM_TMP_ROOT "/app_launched"
#define LITEHEN_SYSTEM_TMP_PATCH_PLUGIN LITEHEN_SYSTEM_TMP_ROOT "/patch_plugin"
#define LITEHEN_SYSTEM_TMP_FPS_SAMPLE LITEHEN_SYSTEM_TMP_ROOT "/fps_sample"

static inline bool litehen_system_tmp_pid_path(char *out, size_t out_sz,
                                             const char *key) {
  if (!out || out_sz == 0) {
    return false;
  }
  int n = snprintf(out, out_sz, "%s/%s.PID", LITEHEN_SYSTEM_TMP_PID_ROOT,
                   key ? key : "");
  return n > 0 && (size_t)n < out_sz;
}
