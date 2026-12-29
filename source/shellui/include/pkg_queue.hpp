/* Copyright (C) 2025 LiteHEN / LightningMods

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.  */

#pragma once

#include <string>

/*
 * A real, serial install queue for PKG installs.
 *
 * Why this exists: pressing a PKG used to spawn its own detached thread that
 * called install_pkg_file() and forgot about it. That looked fine for one
 * PKG at a time, but pressing a second PKG while the first was still
 * transferring either silently did nothing until the first one finished
 * (depending on exactly when sceAppInstUtilInitialize() last ran) or, if
 * pressed within the same instant as the first, failed outright with
 * 0x80020002 (ENOENT) -- a race inside AppInstUtil's own call when it's
 * entered from two threads at once. Neither is "queued"; both just look
 * broken from the press.
 *
 * This replaces that with one background worker that takes PKGs strictly
 * one at a time: register it with install_pkg_file(), wait a few seconds
 * (kInterInstallDelayUs in the .cpp) for AppInstUtil's own bookkeeping to
 * settle, then move on to whatever's next. There is deliberately NO polling
 * of sceAppInstUtilGetInstallStatus() here -- that caused a kernel panic on
 * hardware the one time this queue tried it (see pkg_installer.hpp's
 * get_install_status() doc comment) -- so "done"/"failed" for the actual
 * transfer still comes from the system's own notifications and Downloads
 * list, not from this queue. What this queue guarantees on its own is
 * narrower but still real: only one install_by_package() call in flight at
 * a time, and a repeat press on a PKG that's still queued or was started
 * within the last few minutes is rejected as a duplicate instead of
 * silently kicking off a second install_by_package() call for the same
 * content (which looks like the install restarting from zero).
 */

/** Queue a PKG for installation. Returns immediately -- the actual install
 * (and, if this is the only queued item, starting the one-time worker
 * thread) happens in the background. Safe to call from the UI thread. */
void enqueue_pkg_install(const std::string &system_path,
                         const std::string &shellui_path,
                         const std::string &name);
