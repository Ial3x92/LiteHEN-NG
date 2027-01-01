/* Copyright (C) 2026 OnionHEN / LightningMods */
/* Modifications (C) 2026 LiteHEN / Ial3x92 */

#include "launch_pipeline.h"

#include "bootstrap_notify.h"

#include <elfldr_remote.h>
#include <litehen/log.h>
#include <litehen/payload.h>
#include <litehen/platform.h>
#include <litehen/proc_query.h>
#include <litehen/ready.h>

#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern uint8_t daemon_start[];
extern const unsigned int daemon_size;
extern uint8_t util_start[];
extern const unsigned int util_size;
extern uint8_t litehen_elfldr_start[];
extern const unsigned int litehen_elfldr_size;
extern uint8_t kstuff_start[];
extern const unsigned int kstuff_size;

int sceKernelGetProcessName(int pid, char *name);
int sceKernelMprotect(void *addr, size_t len, int prot);

typedef struct LaunchContext {
  uint16_t loader_port;
} LaunchContext;

static void stop_owned_service(const char *ready_name,
                               const char *expected_process_name) {
  pid_t pid = -1;
  if (!litehen_ready_read_pid(ready_name, &pid) || pid <= 1) {
    litehen_ready_clear(ready_name);
    return;
  }

  char process_name[32] = {0};
  if (!litehen_proc_is_alive(pid) ||
      sceKernelGetProcessName(pid, process_name) != 0 ||
      strcmp(process_name, expected_process_name) != 0) {
    LOG_WARN("Ignoring stale %s ownership marker pid=%d", ready_name,
             (int)pid);
    litehen_ready_clear(ready_name);
    return;
  }

  LOG_INFO("Stopping owned %s pid=%d", ready_name, (int)pid);
  if (kill(pid, SIGKILL) != 0 && errno != ESRCH)
    LOG_ERROR("Failed to stop owned %s pid=%d: %s", ready_name, (int)pid,
              strerror(errno));
  litehen_ready_clear(ready_name);
}

static bool loader_available(uint16_t port) {
  return port == LITEHEN_ELFLDR_PORT ? elfldr_remote_litehen_available()
                                   : elfldr_remote_available_on(port);
}

static bool wait_litehen_loader(int timeout_ms) {
  const int poll_ms = 200;
  for (int waited = 0; waited < timeout_ms; waited += poll_ms) {
    if (elfldr_remote_litehen_available())
      return true;
    usleep((useconds_t)poll_ms * 1000);
  }
  return false;
}

static bool ensure_private_loader(void) {
  if (elfldr_remote_litehen_available()) {
    LOG_WARN("embedded elfldr :9020 already available");
    return true;
  }

  LOG_DEBUG("Starting embedded elfldr on %u via external %u ...",
            LITEHEN_ELFLDR_PORT, ELFLDR_REMOTE_PORT);
  if (!elfldr_remote_send_bytes_to(ELFLDR_REMOTE_PORT, litehen_elfldr_start,
                                   litehen_elfldr_size)) {
    LOG_ERROR("  embedded elfldr launch send failed");
    return false;
  }

  if (wait_litehen_loader(10000)) {
    LOG_DEBUG("  embedded elfldr :9020 ready");
    return true;
  }

  LOG_DEBUG("  embedded elfldr :9020 did not become ready");
  return false;
}


static bool launch_blob(LaunchContext *context, const uint8_t *elf, size_t size,
                        const char *label, const char *wait_name) {
  if (context->loader_port != ELFLDR_REMOTE_PORT &&
      !loader_available(context->loader_port)) {
    context->loader_port = ELFLDR_REMOTE_PORT;
  }

  LOG_DEBUG("%u memory ELF: %s (%zu bytes)", context->loader_port, label,
            size);
  if (!elfldr_remote_send_bytes_to(context->loader_port, elf, size)) {
    if (context->loader_port != ELFLDR_REMOTE_PORT &&
        elfldr_remote_send_bytes_to(ELFLDR_REMOTE_PORT, elf, size)) {
      LOG_ERROR("  send via %u failed; fallback %u accepted %s",
                context->loader_port, ELFLDR_REMOTE_PORT, label);
      context->loader_port = ELFLDR_REMOTE_PORT;
    } else {
      LOG_ERROR("  send FAILED %s", label);
      return false;
    }
  }

  for (int i = 0; i < 30; ++i) {
    if (wait_name && litehen_find_pid_substr(wait_name) > 0) {
      LOG_DEBUG("  running: %s", wait_name);
      return true;
    }
    sleep(1);
  }
  LOG_DEBUG("  sent %s (process name not seen yet, continuing)", label);
  return true;
}

static void prepare_service_markers(void) {
  stop_owned_service(LITEHEN_READY_DAEMON, "litehen_daemon.elf");
  stop_owned_service(LITEHEN_READY_UTIL, "litehen_util.elf");
  litehen_ready_clear(LITEHEN_READY_KSTUFF);
  litehen_ready_clear(LITEHEN_FLAG_UTIL_BOOTED);
  litehen_ready_clear(LITEHEN_FLAG_FPS_OVERLAY);
}

static bool launch_util(LaunchContext *context) {
  LOG_DEBUG("Starting util via %u ...", context->loader_port);
  if (!launch_blob(context, util_start, util_size, "util", "litehen_util.elf")) {
    bootstrap_notify("notify.elfldr.launch_util");
    return false;
  }
  if (!litehen_ready_wait(LITEHEN_READY_UTIL, 15000, 200))
    LOG_WARN("util ready timeout -- continuing (process may still be starting)");
  return true;
}

static void launch_kstuff(LaunchContext *context, uint32_t firmware_version,
                          bool autoload) {
  (void)context;
  (void)firmware_version;
  (void)autoload;
  
  // kstuff disabilitato nella versione LiteHEN
  LOG_DEBUG("kstuff bypassed (disabled in Lite build)");
  litehen_ready_signal(LITEHEN_READY_KSTUFF);
}

static bool launch_daemon(LaunchContext *context) {
  LOG_DEBUG("Starting daemon via %u (toolbox inject) ...",
            context->loader_port);
  if (!launch_blob(context, daemon_start, daemon_size, "daemon",
                   "litehen_daemon.elf")) {
    bootstrap_notify("notify.elfldr.launch_daemon");
    return false;
  }
  if (!litehen_ready_wait(LITEHEN_READY_DAEMON, 20000, 200))
    LOG_WARN("daemon ready timeout -- continuing");
  return true;
}

int bootstrap_launch_services(uint32_t firmware_version, bool kstuff_autoload) {
  if (!elfldr_remote_available()) {
    LOG_DEBUG("FATAL: no elfldr on 127.0.0.1:9021");
    bootstrap_notify("notify.elfldr.need_9021");
    return -2;
  }

  LaunchContext context = {
      .loader_port = ensure_private_loader() ? LITEHEN_ELFLDR_PORT
                                             : ELFLDR_REMOTE_PORT,
  };
  LOG_DEBUG("payload loader port: %u", context.loader_port);
  LOG_DEBUG("launching embedded ELFs (serialized)");
  /* No artificial pre-launch wait: inject as early as possible so the window in
   * which the user can scroll before the toolbox is hooked is minimal. Ordering
   * is already enforced by the per-service ready-waits (launch_util waits for
   * LITEHEN_READY_UTIL, launch_daemon for LITEHEN_READY_DAEMON) and by the
   * sprx-ready gate in cmd_enable_toolbox, so dropping the sleep does not risk a
   * not-ready inject. */

  prepare_service_markers();
  if (!launch_util(&context))
    return -2;
  launch_kstuff(&context, firmware_version, kstuff_autoload);
  return launch_daemon(&context) ? 0 : -2;
}
