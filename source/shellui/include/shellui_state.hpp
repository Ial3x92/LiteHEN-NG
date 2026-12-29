/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * Toolbox / settings UI runtime state. All ShellUI session state lives on g_ui.
 */
#pragma once

#include "shellui_types.hpp"
#include "toolbox_route.hpp"

#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <vector>

struct LitePluginEntry {
  std::string id;   /* toggle/button id on the page */
  std::string path; /* absolute path to the .plugin */
  std::string name; /* file name shown in the list */
};

struct SprxEntry {
  std::string id;   /* toggle/button id on the page */
  std::string path; /* absolute path to the .prx/.sprx */
  std::string name; /* file name shown in the list */
};

struct PkgFileEntry {
  std::string id;          /* button id on the page */
  std::string shellui_path; /* ShellUI-visible path (opendir/stat) */
  std::string system_path;  /* real on-disk path, passed to AppInstUtil */
  std::string name;          /* file name shown in the list */
};

/** Settings page / resource-stream context for ShellUI hooks. */
struct ToolboxUiState {
  toolbox::Page active_page = toolbox::Page::None;
  toolbox::Page parent_page = toolbox::Page::None;
  toolbox::Page child_page = toolbox::Page::None;

  bool cheats_shortcut_activated = false;
  bool cheats_shortcut_activated_not_open = false;

  std::string running_tid;
  bool is_game_open = true;
  bool is_current_game_open = true;
  std::string current_menu_tid;
  std::string current_cheat_tid;
  int cheat_enabled_map[toolbox::kCheatMapSize]{};

  std::vector<PayloadEntry> payloads_list;
  std::vector<LitePluginEntry> lite_plugins_list;
  std::vector<SprxEntry> sprx_list;
  std::vector<PkgFileEntry> pkg_files_list;
  /* .plugin path -> appid of the game open when it was started. A .plugin is a
   * separate process: it counts as active until it is switched off. */
  std::map<std::string, int> lite_plugins_active;
  std::vector<PayloadEntry> auto_payloads_list;
  std::vector<Payloads_Apps> payloads_apps_list;
  std::vector<GameEntry> games_list;

  /* Save export: the list shown by saves_export.xml, and the one the
   * person picked, kept until the USB-picker page (or a direct export,
   * when only one USB is mounted) is resolved. */
  std::vector<SaveEntry> saves_list;
  SaveEntry saves_pending;

  /* Save import: the zips found on USB (saves_import.xml) and the one
   * picked, kept until the destination-profile picker (or a direct import,
   * when only one local uid exists) is resolved. */
  std::vector<SaveImportEntry> save_imports_list;
  SaveImportEntry save_import_pending;
  std::vector<LocalUidEntry> local_uids_list;

  /* The plugin whose config page is active; a registry key ("kstuff"/…). */
  std::string active_plugin;

  void set_active_page(toolbox::Page page) {
    if (toolbox::restores_parent_on_pop(page) && active_page != page) {
      parent_page = active_page;
      child_page = page;
    }
    active_page = page;
  }

  bool is_active_page(toolbox::Page page) const {
    return active_page == page;
  }

  void leave_page(toolbox::Page page) {
    if (child_page == page) {
      if (active_page == page)
        active_page = parent_page;
      parent_page = toolbox::Page::None;
      child_page = toolbox::Page::None;
      return;
    }
    if (active_page == page)
      active_page = toolbox::Page::None;
  }

  void clear_cheat_shortcuts() {
    cheats_shortcut_activated = false;
    cheats_shortcut_activated_not_open = false;
  }

  bool any_cheat_shortcut() const {
    return cheats_shortcut_activated || cheats_shortcut_activated_not_open;
  }

  bool reset_cheats_if_tid_changed(std::string_view new_tid) {
    return toolbox::reset_cheat_map_if_tid_changed(
        current_cheat_tid, cheat_enabled_map, toolbox::kCheatMapSize, new_tid);
  }

  void set_cheat_enabled(int cheat_id, bool enabled) {
    toolbox::set_cheat_enabled(cheat_enabled_map, toolbox::kCheatMapSize,
                               cheat_id, enabled);
  }

  bool get_cheat_enabled(int cheat_id) const {
    return toolbox::get_cheat_enabled(cheat_enabled_map, toolbox::kCheatMapSize,
                                      cheat_id);
  }
};

extern ToolboxUiState g_ui;
