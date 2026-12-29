/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * Serialized Toolbox ELF inject into one SceShellUI PID.
 * When to inject (immediate vs rest) lives in daemon_inject.cpp.
 */
#pragma once

#include <mutex>
#include <sys/types.h>
#include <unistd.h>

#include <litehen/ready.h>

namespace litehen {

enum class ToolboxInjectionResult {
  AlreadyReady,
  Injected,
  TargetNotFound,
  InjectFailed,
  ReadyTimeout,
  TargetChanged,
};

struct ToolboxInjectionOutcome {
  ToolboxInjectionResult result;
  pid_t pid;

  bool ready() const noexcept {
    return result == ToolboxInjectionResult::AlreadyReady ||
           result == ToolboxInjectionResult::Injected;
  }
};

class ToolboxInject final {
public:
  bool is_ready_for(pid_t pid) const noexcept {
    return litehen_ready_matches_pid(LITEHEN_READY_TOOLBOX, pid);
  }

  template <typename ResolvePid, typename InjectFn>
  ToolboxInjectionOutcome inject(ResolvePid resolve_pid, InjectFn inject_fn,
                                 int timeout_ms, int poll_ms,
                                 pid_t expected_pid = 0) {
    std::lock_guard<std::mutex> lock(mutex_);

    const pid_t resolved_before = resolve_pid();
    if (expected_pid > 1) {
      /* An event PID is authoritative; reject only an observed replacement. */
      if (resolved_before > 1 && resolved_before != expected_pid) {
        return {ToolboxInjectionResult::TargetChanged, expected_pid};
      }
    }
    const pid_t pid = expected_pid > 1 ? expected_pid : resolved_before;
    if (pid <= 0) {
      return {ToolboxInjectionResult::TargetNotFound, pid};
    }
    if (is_ready_for(pid)) {
      return {ToolboxInjectionResult::AlreadyReady, pid};
    }

    /* Stale marker is another PID; ready file is not the rest-resume signal. */
    litehen_ready_clear(LITEHEN_READY_TOOLBOX);
    if (!inject_fn(pid)) {
      litehen_ready_clear(LITEHEN_READY_TOOLBOX);
      return {ToolboxInjectionResult::InjectFailed, pid};
    }
    /*
     * Poll for the ready marker, but abort early if SceShellUI is replaced by
     * a newer PID while we wait. This used to be a single blocking wait of the
     * full timeout_ms: when the user navigated the UI during boot the shell
     * relaunched, the injected PID never signalled ready, and this stalled the
     * whole timeout (~45s, "ReadyTimeout") -- and, holding mutex_, blocked
     * injecting the new shell for that whole time. Re-checking resolve_pid()
     * each poll turns that into an immediate TargetChanged + handover to the
     * live PID. The replacement check is done before the ready check so a PID
     * that goes ready just as the shell is superseded still yields
     * TargetChanged (matches the original post-wait behaviour).
     */
    for (int waited_ms = 0;; waited_ms += poll_ms) {
      const pid_t live = resolve_pid();
      if (live > 1 && live != pid) {
        litehen_ready_clear(LITEHEN_READY_TOOLBOX);
        return {ToolboxInjectionResult::TargetChanged, pid};
      }
      if (is_ready_for(pid)) {
        return {ToolboxInjectionResult::Injected, pid};
      }
      if (waited_ms >= timeout_ms) {
        litehen_ready_clear(LITEHEN_READY_TOOLBOX);
        return {ToolboxInjectionResult::ReadyTimeout, pid};
      }
      usleep(static_cast<useconds_t>(poll_ms) * 1000);
    }
  }

private:
  mutable std::mutex mutex_;
};

} // namespace litehen
