/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.
*/

#include "bootstrap_assets.h"
#include "bootstrap_config.h"
#include "bootstrap_filesystem.h"
#include "bootstrap_notify.h"
#include "bootstrap_runtime.h"
#include "launch_pipeline.h"
#include "payload_autostart.h"

#include <litehen/log.h>

int main(void) {
  LOG_DEBUG("[BOOT 1/7] config_load...");

  BootstrapConfig config{};
  if (!bootstrap_config_load(&config)) {
    bootstrap_notify("[BOOT FAIL] config_load");
    return -1;
  }

  LOG_DEBUG("[BOOT 2/7] raise_privileges...");

  if (!bootstrap_runtime_prepare()) {
    bootstrap_notify("[BOOT FAIL] raise_privileges");
    return -1;
  }
  bootstrap_runtime_enable_remote_logging();

  LOG_DEBUG("[BOOT 3/7] mount_system...");
  LOG_DEBUG("============== Spawner (Bootstrapper) Started =================");
  bootstrap_filesystem_create_directories();
  if (!bootstrap_filesystem_mount_system()) {
    bootstrap_notify("[BOOT FAIL] mount_system");
    return -1;
  }

  LOG_DEBUG("[BOOT 4/7] write_assets...");
  LOG_DEBUG("Writing embedded assets ...");
  /* Startup ("Benvenuti") notification removed on purpose: it sat on screen for
   * ~5s before inject and invited the user to scroll, which races the mono hook
   * install and crashes SceShellUI. Keep writing the embedded assets; only the
   * later "Toolbox online" toast remains. */
  (void)bootstrap_assets_write();
  LOG_DEBUG("   Written!");

  bootstrap_filesystem_disable_updates();

  LOG_DEBUG("[BOOT 5/7] launch_services...");
  const int launch_result = bootstrap_launch_services(
      config.firmware_version, config.kstuff_autoload);
  if (launch_result != 0) {
    bootstrap_notify("[BOOT FAIL] launch_services err=%d", launch_result);
    return launch_result;
  }

  LOG_DEBUG("[BOOT 6/7] autostart...");
  bootstrap_payload_autostart();

  LOG_DEBUG("[BOOT 7/7] DONE!");
  LOG_DEBUG("============== Spawner (Bootstrapper) Finished =================");
  return 0;
}
