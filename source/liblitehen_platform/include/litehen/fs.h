/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * Shared filesystem helpers (if_exists / touch / rmtree).
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** True if path exists (stat succeeds). */
bool if_exists(const char *path);

/** Create or truncate empty file at path (mode 0777). */
bool touch_file(const char *path);

/** Recursively delete directory tree at path. */
bool rmtree(const char *path);

typedef void (*litehen_fs_progress_fn)(size_t completed, size_t total,
                                     void *user);

/** Recursively delete a tree and report completed entries, including dirs. */
bool rmtree_with_progress(const char *path, litehen_fs_progress_fn progress,
                          void *user);

#ifdef __cplusplus
}
#endif
