/* Copyright (C) 2025 OnionHEN / LightningMods */
/* Modifications (C) 2026 LiteHEN / Ial3x92 */

#include "toolbox_route.hpp"
#include "plugins_registry.hpp"

namespace toolbox {

RouteResult resolve_resource(const RouteInput &in) {
  RouteResult out{};

  if (in.resource == kOgDebugXml) {
    out.page = Page::RedirectOgDebug;
    return out;
  }

  out.flags.is_payloads = (in.resource == in.names.payloads_xml);
  out.flags.is_debug_settings = (in.resource == in.names.debug_settings_xml);
  out.flags.is_cheats = (in.resource == in.names.cheats_xml);
  out.flags.is_auto_payload = (in.resource == kAutoPayloadsXml);
  out.flags.is_plugins = (in.resource == kPluginsXml);
  out.flags.is_lite_plugins = (in.resource == kLitePluginsXml);
  out.flags.is_sprx_plugins = (in.resource == kSprxPluginsXml);
  out.flags.is_pkg_installer = (in.resource == kPkgInstallerXml);
  out.flags.is_plugin_config =
      (litehen::plugins::find_by_config_xml_resource(in.resource) != nullptr);
  out.flags.is_account = (in.resource == kAccountXml);
  out.flags.is_plapps = (in.resource == kPlappsXml);
  out.flags.is_cheat_progress = (in.resource == kCheatProgressXml);
  out.flags.is_remote_play = (in.resource == kRemotePlayXml);
  out.flags.is_su_menu = (in.resource == kSuperuserXml);
  out.flags.is_saves_export = (in.resource == kSavesExportXml);
  out.flags.is_saves_export_usb = (in.resource == kSavesExportUsbXml);
  out.flags.is_saves_import = (in.resource == kSavesImportXml);
  out.flags.is_saves_import_user = (in.resource == kSavesImportUserXml);

  if (in.cheats_shortcut || in.cheats_shortcut_not_open) {
    out.flags.is_debug_settings = false;
    out.flags.is_cheats = true;
    out.shortcut_forced_cheats = true;
  }

  if (out.flags.is_debug_settings) {
    out.page = Page::DebugSettings;
  } else if (out.flags.is_payloads) {
    out.page = Page::Payloads;
  } else if (out.flags.is_plugins) {
    out.page = Page::Plugins;
  } else if (out.flags.is_lite_plugins) {
    out.page = Page::LitePlugins;
  } else if (out.flags.is_sprx_plugins) {
    out.page = Page::SprxPlugins;
  } else if (out.flags.is_pkg_installer) {
    out.page = Page::PkgInstaller;
  } else if (out.flags.is_plugin_config) {
    out.page = Page::PluginConfig;
  } else if (out.flags.is_cheats) {
    out.page = Page::Cheats;
    out.clear_cheat_shortcuts_after = true;
  } else if (out.flags.is_auto_payload) {
    out.page = Page::AutoPayloads;
  } else if (out.flags.is_account) {
    out.page = Page::Account;
  } else if (out.flags.is_plapps) {
    out.page = Page::Plapps;
  } else if (out.flags.is_cheat_progress) {
    out.page = Page::CheatProgress;
  } else if (out.flags.is_remote_play) {
    out.page = Page::RemotePlay;
  } else if (out.flags.is_su_menu) {
    out.page = Page::SuperuserPass;
  } else if (out.flags.is_saves_export) {
    out.page = Page::SavesExport;
  } else if (out.flags.is_saves_export_usb) {
    out.page = Page::SavesExportUsb;
  } else if (out.flags.is_saves_import) {
    out.page = Page::SavesImport;
  } else if (out.flags.is_saves_import_user) {
    out.page = Page::SavesImportUser;
  } else {
    out.page = Page::None;
  }

  return out;
}

} // namespace toolbox
