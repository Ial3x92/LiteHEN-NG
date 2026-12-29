/* Copyright (C) 2026 LiteHEN contributors
 * Save export: dynamic Toolbox XML pages (games list, USB picker).
 */
#include "saves_xml.hpp"
#include <string>
#include <cstdlib>

#include "ipc.hpp"
#include "litehen_cjson.hpp"
#include "ps5_settings_ui.hpp"
#include "shellui_state.hpp"
#include "toolbox_i18n.hpp"

#include <litehen/log.h>

#include <cstdlib>

/* Already initialized elsewhere in shellui (SceShellUI itself keeps
 * UserService up); same call account_activator.cpp uses for the current
 * user, here resolved for an arbitrary local uid instead. */
extern "C" int sceUserServiceGetUserName(int, char *, size_t);

namespace {

/* uid is the same hex8 user_id string import_save() parses with strtoul();
 * resolve it to the profile's PSN display name for the picker instead of
 * showing the raw id. Empty on any failure (account removed from the
 * console since its save folder was created, read error, etc.) so the
 * caller can fall back to the uid itself. */
std::string resolve_profile_name(const std::string &uid_hex) {
  const int user_id = static_cast<int>(std::strtoul(uid_hex.c_str(), nullptr, 16));
  char name[100] = {0};
  if (sceUserServiceGetUserName(user_id, name, sizeof(name)) != 0 || !name[0])
    return std::string();
  return std::string(name);
}

} // namespace

void generate_saves_export_xml(std::string &new_xml) {
  ps5ui::Page page("id_saves_export", toolbox_i18n::tr("saves.export.title"));

  std::string reply;
  const bool ok = IPC_Client::getInstance(true).ListSaves(reply);
  if (!ok) {
    LOG_ERROR("saves_xml: ListSaves IPC call failed");
  }
  litehen_cjson::Root saves(ok ? reply : "[]");
  if (ok && !saves) {
    LOG_ERROR("saves_xml: ListSaves reply is not valid JSON: %s",
              reply.c_str());
  }

  int index = 0;
  if (saves && cJSON_IsArray(saves.get())) {
    cJSON *entry = nullptr;
    cJSON_ArrayForEach(entry, saves.get()) {
      const std::string uid = litehen_cjson::string_item(entry, "uid", "");
      const std::string tid = litehen_cjson::string_item(entry, "tid", "");
      const int count = litehen_cjson::int_item(entry, "count", 0);
      std::string title = litehen_cjson::string_item(entry, "title", "");
      if (uid.empty() || tid.empty() || count <= 0)
        continue;
      if (title.empty())
        title = tid;

      SaveEntry row;
      row.uid = uid;
      row.tid = tid;
      row.title = title;
      row.count = count;
      row.id = "id_litehen_save_pick_" + std::to_string(index);
      g_ui.saves_list.push_back(row);

      page.button(row.id, title,
                  toolbox_i18n::format("saves.export.entry_sub", tid.c_str(),
                                        count),
                  std::nullopt, std::nullopt, ps5ui::Style::None,
                  toolbox_i18n::format("saves.export.pick.confirm",
                                        title.c_str(), count),
                  toolbox_i18n::tr("saves.export.pick.confirm_phrase"));
      ++index;
    }
  }

  LOG_DEBUG("saves_xml: export page built, %d save(s) shown", index);

  if (index == 0) {
    page.label("id_saves_export_empty", toolbox_i18n::tr("saves.export.empty"),
               ps5ui::Style::Center);
  }

  new_xml = page.build();
}

void generate_saves_export_usb_xml(std::string &new_xml) {
  ps5ui::Page page("id_saves_export_usb",
                   toolbox_i18n::tr("saves.export.usb.title"));

  std::string reply;
  const bool ok = IPC_Client::getInstance(true).ListSaveUsb(reply);
  if (!ok) {
    LOG_ERROR("saves_xml: ListSaveUsb IPC call failed");
  }
  litehen_cjson::Root usb(ok ? reply : "[]");
  if (ok && !usb) {
    LOG_ERROR("saves_xml: ListSaveUsb reply is not valid JSON: %s",
              reply.c_str());
  }

  int shown = 0;
  if (usb && cJSON_IsArray(usb.get())) {
    cJSON *entry = nullptr;
    cJSON_ArrayForEach(entry, usb.get()) {
      const int idx = litehen_cjson::int_item(entry, "index", -1);
      if (idx < 0)
        continue;
      const std::string id = "id_litehen_save_usb_" + std::to_string(idx);
      page.button(id,
                  toolbox_i18n::format("saves.export.usb_fmt", idx),
                  std::nullopt, std::nullopt, std::nullopt,
                  ps5ui::Style::None);
      ++shown;
    }
  }

  LOG_DEBUG("saves_xml: USB picker page built, %d drive(s) shown", shown);

  if (shown == 0) {
    page.label("id_saves_export_usb_empty",
               toolbox_i18n::tr("saves.export.no_usb"), ps5ui::Style::Center);
  }

  new_xml = page.build();
}

void generate_saves_import_xml(std::string &new_xml) {
  ps5ui::Page page("id_saves_import", toolbox_i18n::tr("saves.import.title"));

  std::string reply;
  const bool ok = IPC_Client::getInstance(true).ListSaveImports(reply);
  if (!ok) {
    LOG_ERROR("saves_xml: ListSaveImports IPC call failed");
  }
  litehen_cjson::Root imports(ok ? reply : "[]");
  if (ok && !imports) {
    LOG_ERROR("saves_xml: ListSaveImports reply is not valid JSON: %s",
              reply.c_str());
  }

  int index = 0;
  if (imports && cJSON_IsArray(imports.get())) {
    cJSON *entry = nullptr;
    cJSON_ArrayForEach(entry, imports.get()) {
      const std::string tid = litehen_cjson::string_item(entry, "tid", "");
      const int usb_index = litehen_cjson::int_item(entry, "usb_index", -1);
      if (tid.empty() || usb_index < 0)
        continue;

      SaveImportEntry row;
      row.tid = tid;
      row.usb_index = usb_index;
      row.id = "id_litehen_import_pick_" + std::to_string(index);
      g_ui.save_imports_list.push_back(row);

      page.button(row.id, tid,
                  toolbox_i18n::format("saves.import.entry_sub", usb_index),
                  std::nullopt, std::nullopt, ps5ui::Style::None,
                  toolbox_i18n::format("saves.import.pick.confirm",
                                        tid.c_str()),
                  toolbox_i18n::tr("saves.import.pick.confirm_phrase"));
      ++index;
    }
  }

  LOG_DEBUG("saves_xml: import page built, %d zip(s) shown", index);

  if (index == 0) {
    page.label("id_saves_import_empty", toolbox_i18n::tr("saves.import.empty"),
               ps5ui::Style::Center);
  }

  new_xml = page.build();
}

void generate_saves_import_user_xml(std::string &new_xml) {
  ps5ui::Page page("id_saves_import_user",
                   toolbox_i18n::tr("saves.import.user.title"));

  std::string reply;
  const bool ok = IPC_Client::getInstance(true).ListLocalUids(reply);
  if (!ok) {
    LOG_ERROR("saves_xml: ListLocalUids IPC call failed");
  }
  litehen_cjson::Root uids(ok ? reply : "[]");
  if (ok && !uids) {
    LOG_ERROR("saves_xml: ListLocalUids reply is not valid JSON: %s",
              reply.c_str());
  }

  int shown = 0;
  if (uids && cJSON_IsArray(uids.get())) {
    cJSON *entry = nullptr;
    cJSON_ArrayForEach(entry, uids.get()) {
      const std::string uid = litehen_cjson::string_item(entry, "uid", "");
      if (uid.empty())
        continue;

      LocalUidEntry row;
      row.uid = uid;
      row.id = "id_litehen_import_user_" + uid;
      g_ui.local_uids_list.push_back(row);

      const std::string profile_name = resolve_profile_name(uid);
      page.button(row.id,
                  toolbox_i18n::format("saves.import.user_fmt",
                      (profile_name.empty() ? uid : profile_name).c_str()),
                  std::nullopt, std::nullopt, std::nullopt, ps5ui::Style::None);
      ++shown;
    }
  }

  LOG_DEBUG("saves_xml: import destination-profile page built, %d profile(s) shown",
            shown);

  if (shown == 0) {
    page.label("id_saves_import_user_empty",
               toolbox_i18n::tr("saves.import.no_profile"), ps5ui::Style::Center);
  }

  new_xml = page.build();
}
