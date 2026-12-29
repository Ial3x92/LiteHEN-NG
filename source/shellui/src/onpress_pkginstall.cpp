/* Copyright (C) 2025 LiteHEN / LightningMods — OnPress PKG installer */
#include "onpress.hpp"
#include "pkg_queue.hpp"
#include "shellui_state.hpp"

namespace {

static OnPressResult prefix_id_pkginstall(OnPressContext &ctx) {
  if (ctx.id.rfind("id_pkginstall_", 0) != 0)
    return OnPressResult::NotMine;

  /* This id doesn't persist anything to config.ini, so skip the dispatcher's
   * settings_commit()/SaveSettings() on the way out -- that write-to-disk was
   * happening synchronously on the UI thread on every single press and was
   * the real source of the remaining stall once the confirm dialog and the
   * install itself were already off the UI thread. */
  ctx.dirty = false;

  for (const auto &entry : g_ui.pkg_files_list) {
    if (entry.id != ctx.id)
      continue;

    /* enqueue_pkg_install() itself returns immediately (just pushes onto the
     * queue and wakes its one background worker) -- no thread to spawn here
     * anymore. The worker installs strictly one PKG at a time, waiting for
     * AppInstUtil to report each one genuinely finished before starting the
     * next, instead of every press racing its own independent thread into
     * sceAppInstUtilInstallByPackage() at once. */
    enqueue_pkg_install(entry.system_path, entry.shellui_path, entry.name);
    break;
  }
  return OnPressResult::Consumed;
}

} // namespace

static const OnPressPrefixEntry kPkgInstallPrefix[] = {
    {"id_pkginstall_", prefix_id_pkginstall},
};

const OnPressPrefixEntry *onpress_pkginstall_prefix(size_t *count) {
  *count = sizeof(kPkgInstallPrefix) / sizeof(kPkgInstallPrefix[0]);
  return kPkgInstallPrefix;
}
