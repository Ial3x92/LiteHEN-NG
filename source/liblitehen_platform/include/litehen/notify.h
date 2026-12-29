/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * Shared system notification toast.
 *
 * Use litehen_notify(show_wm, fmt, ...) everywhere for the watermark form.
 * ShellUI keeps a separate notify(const char*, ...) overload in shellui_notify.cpp
 * (string literals would be ambiguous with a bool-first overload).
 *
 * Pure C call sites may use:  #define notify(wm, ...) litehen_notify((wm), __VA_ARGS__)
 *
 * IMPORTANT (ShellUI injectees):
 *   Do NOT call sceKernelSendNotificationRequest by name from this library.
 *   Injected payloads resolve that symbol as a *function pointer* via dlsym;
 *   a direct CALL would execute the pointer's storage as code (SIGSEGV/SIGILL).
 *   Hosts must register the real sender with litehen_notify_set_send().
 */

#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <litehen/notify_i18n.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Kernel/userland toast send — matches sceKernelSendNotificationRequest. */
typedef int32_t (*litehen_notify_send_fn)(int32_t device, void *req, size_t size,
                                        int32_t blocking);
typedef int32_t (*litehen_notify_rich_send_fn)(int32_t user_id, bool is_logged,
                                             const char *payload);

/**
 * Install the send implementation for this process.
 * - util/daemon/bootstrapper: pass the real linked sceKernelSendNotificationRequest
 * - shellui: pass a trampoline that calls through the dlsym'd pointer
 * Must be called before any litehen_notify / notify().
 */
void litehen_notify_set_send(litehen_notify_send_fn fn);
void litehen_notify_set_rich_send(litehen_notify_rich_send_fn fn);

void litehen_notify_v(int show_watermark, const char *fmt, va_list ap);
void litehen_notify(int show_watermark, const char *fmt, ...);
/**
 * Debug-style toast (SDK notify_debug): text only, no system icon.
 * Uses the same key + litehen_notify_tr i18n path as litehen_notify.
 * Pass stable notify.* keys from the i18n notifications catalog.
 */
void litehen_notify_debug_v(const char *fmt, va_list ap);
void litehen_notify_debug(const char *fmt, ...);
void litehen_notify_rich(const char *message, const char *sub_message,
                       const char *icon_url, const char *preview_icon,
                       const char *notification_id);

/**
 * Format a notification body: litehen_notify_tr(key) then vsnprintf.
 * show_watermark non-zero prefixes "[LiteHEN] ".
 */
void litehen_notify_format(char *out, size_t out_sz, int show_watermark,
                         const char *fmt, va_list ap);

#if !defined(__cplusplus) && !defined(LITEHEN_NOTIFY_NO_LEGACY_MACRO)
/* Historical C name — not defined in C++ (avoids overload ambiguity). */
#define notify(show_wm, ...) litehen_notify((show_wm), __VA_ARGS__)
#endif

#ifdef __cplusplus
}
#endif
