/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * PKG install via libSceAppInstUtil.sprx, called directly from ShellUI.
 * Adapted from OnionHEN (GPL-3.0-or-later), the project LiteHEN derives from.
 *
 * sceAppInstUtilInstallByPackage() only registers the install task and
 * returns immediately; the actual copy/install work happens at the system
 * level afterwards. There is no blocking loop here on purpose.
 */
#pragma once

#include <string>

struct PkgInstallerResult {
  bool started = false;
  int error_code = 0;
  std::string name;
  /** Which step produced error_code — shown in the failure toast since
   * ShellUI has no persisted log file to check on a retail unit. */
  std::string stage;
  /** Set only when started is true. AppInstUtil's own handle for this
   * install, needed to poll get_install_status() below -- it only becomes
   * known once install_by_package() itself has returned it, so a fresh
   * PkgInstallerResult can't carry it in advance. */
  std::string content_id;
};

/** True for a case-insensitive ".pkg" basename (rejects "." and bare ".pkg"). */
bool has_pkg_suffix(const std::string &name);

/**
 * Starts installing a PKG already found at `shellui_path` (ShellUI's own
 * filesystem view, used to validate the file exists) by handing the real
 * on-disk path `system_path` to AppInstUtil.
 */
PkgInstallerResult install_pkg_file(const std::string &system_path,
                                    const std::string &shellui_path,
                                    const std::string &name);

/**
 * Polls AppInstUtil for how `content_id` (from a started PkgInstallerResult)
 * is actually doing. Returns false if the status itself couldn't be read
 * (content_id unknown to AppInstUtil right now, symbol missing, etc.) --
 * callers should treat that as "try again shortly", not as a hard failure,
 * since a task can briefly be unreadable between being registered and
 * actually starting to transfer.
 *
 * On true: `done` is set once the real install has finished (the official
 * "playable" status) or failed (error_code != 0, with error_desc filled in
 * when AppInstUtil supplied one) -- so a caller doing its own polling loop
 * can stop as soon as `done` comes back true, success or failure. `percent`
 * is 0..100 when AppInstUtil reports sizes, 0 otherwise (e.g. right after
 * registration, before any bytes have moved).
 *
 * CAUTION, hardware-confirmed: calling the real sceAppInstUtilGetInstallStatus
 * symbol this wraps caused a kernel panic the one time pkg_queue.cpp tried
 * polling it, even though AppInstallStatusInstalled's layout matches two
 * independent sources (nexHEN's sdk_defs.h and OnionHEN's own PS5 PKG
 * writeup) -- so it isn't a struct-size mismatch, and the real cause is
 * still unknown. No shipped OnionHEN/LiteHEN code has ever actually called
 * this native function; it only appears as a documented, never-productized
 * pattern in OnionHEN's writeup. Left implemented for reference, but nothing
 * should call it until that's understood -- see pkg_queue.cpp's run_one()
 * for why the queue itself no longer does.
 *
 * Also tried and also ruled out (branch `pkgtest`, kept for reference, not
 * merged): wrapping this call in an authid elevation to ShellCore's own
 * authid (0x3800000000000010), matching how nexHEN always calls this same
 * function. Hardware result was somewhat different this time -- not a kernel
 * panic/reboot, but a system error dialog on press, LiteHEN itself crashing
 * along with it, and the PKG still ending up registered in the system's own
 * Downloads list afterwards. The LiteHEN crash makes sense in hindsight:
 * this authid elevation targets the current process, which for us (unlike
 * nexHEN, a separate daemon) IS the SceShellUI process LiteHEN is injected
 * into, so flipping its authid mid-flight plausibly destabilizes whatever
 * LiteHEN itself depends on there, not just AppInstUtil. Not acceptable
 * either way, and still points at something genuinely wrong with calling
 * this from inside ShellUI's own process on our firmware, not just a
 * missing privilege elevation. */
bool get_install_status(const std::string &content_id, bool &done, double &percent,
                        int &error_code, std::string &error_desc);
