/* Copyright (C) 2026 LiteHEN contributors — OnPress saves-export domain */
#include "onpress.hpp"
#include <string>
#include <vector>
#include <cstdlib>
#include "litehen_cjson.hpp"
#include "saves_xml.hpp"
#include "shellui_state.hpp"
#include "toolbox_navigation.hpp"

#include <litehen/log.h>

#include <cstdlib>
#include <cstring>
#include <pthread.h>

namespace {

constexpr const char *kPickPrefix = "id_litehen_save_pick_";
constexpr const char *kUsbPrefix = "id_litehen_save_usb_";
constexpr const char *kImportPickPrefix = "id_litehen_import_pick_";
constexpr const char *kImportUserPrefix = "id_litehen_import_user_";

/* Lo zip finale (letture dal disco interno + scrittura sulla chiavetta USB)
 * puo' richiedere un paio di secondi: gira su un thread proprio, come gia'
 * si fa per il download dei trucchi, cosi' la ShellUI non resta bloccata
 * mentre il daemon lavora. */
struct ExportSaveJob {
  SaveEntry entry;
  int usb_index;
};

static void *export_save_job_thread(void *arg) {
  ExportSaveJob *job = static_cast<ExportSaveJob *>(arg);
  LOG_DEBUG("onpress_saves: exporting uid=%s tid=%s (%d file(s)) usb=%d",
            job->entry.uid.c_str(), job->entry.tid.c_str(), job->entry.count,
            job->usb_index);
  notify("notify.saves.export.start", job->entry.title.c_str());

  std::string reply;
  const bool ok = IPC_Client::getInstance(true).ExportSave(
      job->entry.uid, job->entry.tid, job->usb_index, reply);
  if (!ok) {
    LOG_ERROR("onpress_saves: ExportSave IPC call failed");
    notify("notify.saves.export.ipc_error");
    delete job;
    return nullptr;
  }
  litehen_cjson::Root res(reply);
  if (!res || !cJSON_IsObject(res.get())) {
    LOG_ERROR("onpress_saves: ExportSave reply is not a JSON object: %s",
              reply.c_str());
    notify("notify.saves.export.error", "");
    delete job;
    return nullptr;
  }
  const char *state = litehen_cjson::string_item(res.get(), "state");
  const std::string detail =
      litehen_cjson::string_item(res.get(), "detail", "");
  if (state && std::strcmp(state, "ok") == 0) {
    LOG_INFO("onpress_saves: export ok, detail=%s", detail.c_str());
    notify("notify.saves.export.ok", job->entry.title.c_str(),
           detail.c_str());
  } else {
    LOG_ERROR("onpress_saves: export failed, detail=%s", detail.c_str());
    notify("notify.saves.export.error", detail.c_str());
  }
  delete job;
  return nullptr;
}

void do_export(int usb_index) {
  auto *job = new ExportSaveJob{g_ui.saves_pending, usb_index};
  pthread_t thr;
  if (pthread_create(&thr, nullptr, export_save_job_thread, job) != 0) {
    LOG_ERROR("onpress_saves: pthread_create failed, exporting inline");
    delete job;
    notify("notify.saves.export.error", "thread");
    return;
  }
  pthread_detach(thr);
}

static OnPressResult prefix_id_save_pick(OnPressContext &ctx) {
  if (ctx.id.rfind(kPickPrefix, 0) != 0) {
    return OnPressResult::NotMine;
  }
  ctx.dirty = false;

  const int index = std::atoi(ctx.id.c_str() + std::strlen(kPickPrefix));
  if (index < 0 || static_cast<size_t>(index) >= g_ui.saves_list.size()) {
    LOG_ERROR("onpress_saves: pick index %d out of range (list size %zu)",
              index, g_ui.saves_list.size());
    notify("notify.saves.export.ipc_error");
    return OnPressResult::Consumed;
  }
  g_ui.saves_pending = g_ui.saves_list[static_cast<size_t>(index)];
  LOG_DEBUG("onpress_saves: picked save uid=%s tid=%s (%d file(s))",
            g_ui.saves_pending.uid.c_str(), g_ui.saves_pending.tid.c_str(),
            g_ui.saves_pending.count);

  std::string reply;
  if (!IPC_Client::getInstance(true).ListSaveUsb(reply)) {
    LOG_ERROR("onpress_saves: ListSaveUsb IPC call failed");
    notify("notify.saves.export.ipc_error");
    return OnPressResult::Consumed;
  }
  litehen_cjson::Root usb(reply);
  if (!usb) {
    LOG_ERROR("onpress_saves: ListSaveUsb reply is not valid JSON: %s",
              reply.c_str());
  }
  int count = 0;
  int only_index = -1;
  if (usb && cJSON_IsArray(usb.get())) {
    cJSON *entry = nullptr;
    cJSON_ArrayForEach(entry, usb.get()) {
      only_index = litehen_cjson::int_item(entry, "index", -1);
      ++count;
    }
  }
  LOG_DEBUG("onpress_saves: %d USB drive(s) mounted", count);

  if (count == 0) {
    notify("notify.saves.export.no_usb");
  } else if (count == 1) {
    do_export(only_index);
  } else {
    if (!toolbox_push_resource("saves_export_usb.xml")) {
      LOG_ERROR("onpress_saves: toolbox_push_resource(saves_export_usb.xml) "
                "failed");
      notify("notify.saves.export.ipc_error");
    }
  }
  return OnPressResult::Consumed;
}

static OnPressResult prefix_id_save_usb(OnPressContext &ctx) {
  if (ctx.id.rfind(kUsbPrefix, 0) != 0) {
    return OnPressResult::NotMine;
  }
  ctx.dirty = false;
  const int usb_index = std::atoi(ctx.id.c_str() + std::strlen(kUsbPrefix));
  do_export(usb_index);
  return OnPressResult::Consumed;
}

/* ── Import ──────────────────────────────────────────────────────────── */

struct ImportSaveJob {
  SaveImportEntry entry;
  std::string uid;
};

static void *import_save_job_thread(void *arg) {
  ImportSaveJob *job = static_cast<ImportSaveJob *>(arg);
  LOG_DEBUG("onpress_saves: importing tid=%s usb=%d -> uid=%s",
            job->entry.tid.c_str(), job->entry.usb_index, job->uid.c_str());
  notify("notify.saves.import.start", job->entry.tid.c_str());

  std::string reply;
  const bool ok = IPC_Client::getInstance(true).ImportSave(
      job->uid, job->entry.tid, job->entry.usb_index, reply);
  if (!ok) {
    LOG_ERROR("onpress_saves: ImportSave IPC call failed");
    notify("notify.saves.import.ipc_error");
    delete job;
    return nullptr;
  }
  litehen_cjson::Root res(reply);
  if (!res || !cJSON_IsObject(res.get())) {
    LOG_ERROR("onpress_saves: ImportSave reply is not a JSON object: %s",
              reply.c_str());
    notify("notify.saves.import.error", "");
    delete job;
    return nullptr;
  }
  const char *state = litehen_cjson::string_item(res.get(), "state");
  const std::string detail =
      litehen_cjson::string_item(res.get(), "detail", "");
  if (state && std::strcmp(state, "ok") == 0) {
    LOG_INFO("onpress_saves: import ok, detail=%s", detail.c_str());
    notify("notify.saves.import.ok", detail.c_str());
  } else {
    LOG_ERROR("onpress_saves: import failed, detail=%s", detail.c_str());
    /* The daemon has no i18n catalog of its own, so a handful of known,
     * user-facing (not bug-report) failures are sent as a stable
     * "<title_id>:<sentinel>" token instead of hardcoded English prose, and
     * translated here. Anything else is a genuine technical error and is
     * shown as-is, raw detail included, since that's worth seeing precisely
     * rather than localized away. */
    static constexpr const char *kNoExistingSaveSuffix = ":no_existing_save";
    const size_t suffix_len = std::strlen(kNoExistingSaveSuffix);
    if (detail.size() > suffix_len &&
        detail.compare(detail.size() - suffix_len, suffix_len,
                        kNoExistingSaveSuffix) == 0) {
      const std::string title = detail.substr(0, detail.size() - suffix_len);
      notify("notify.saves.import.no_existing_save", title.c_str());
    } else {
      notify("notify.saves.import.error", detail.c_str());
    }
  }
  delete job;
  return nullptr;
}

void do_import(const std::string &uid) {
  auto *job = new ImportSaveJob{g_ui.save_import_pending, uid};
  pthread_t thr;
  if (pthread_create(&thr, nullptr, import_save_job_thread, job) != 0) {
    LOG_ERROR("onpress_saves: pthread_create failed, importing inline");
    delete job;
    notify("notify.saves.import.error", "thread");
    return;
  }
  pthread_detach(thr);
}

static OnPressResult prefix_id_import_pick(OnPressContext &ctx) {
  if (ctx.id.rfind(kImportPickPrefix, 0) != 0) {
    return OnPressResult::NotMine;
  }
  ctx.dirty = false;

  const int index = std::atoi(ctx.id.c_str() + std::strlen(kImportPickPrefix));
  if (index < 0 ||
      static_cast<size_t>(index) >= g_ui.save_imports_list.size()) {
    LOG_ERROR("onpress_saves: import pick index %d out of range (list size %zu)",
              index, g_ui.save_imports_list.size());
    notify("notify.saves.import.ipc_error");
    return OnPressResult::Consumed;
  }
  g_ui.save_import_pending =
      g_ui.save_imports_list[static_cast<size_t>(index)];
  LOG_DEBUG("onpress_saves: picked import tid=%s usb=%d",
            g_ui.save_import_pending.tid.c_str(),
            g_ui.save_import_pending.usb_index);

  std::string reply;
  if (!IPC_Client::getInstance(true).ListLocalUids(reply)) {
    LOG_ERROR("onpress_saves: ListLocalUids IPC call failed");
    notify("notify.saves.import.ipc_error");
    return OnPressResult::Consumed;
  }
  litehen_cjson::Root uids(reply);
  if (!uids) {
    LOG_ERROR("onpress_saves: ListLocalUids reply is not valid JSON: %s",
              reply.c_str());
  }
  std::vector<std::string> uid_values;
  if (uids && cJSON_IsArray(uids.get())) {
    cJSON *entry = nullptr;
    cJSON_ArrayForEach(entry, uids.get()) {
      const std::string uid = litehen_cjson::string_item(entry, "uid", "");
      if (!uid.empty())
        uid_values.push_back(uid);
    }
  }
  LOG_DEBUG("onpress_saves: %zu local uid(s) available for import",
            uid_values.size());

  if (uid_values.empty()) {
    notify("notify.saves.import.no_profile");
  } else if (uid_values.size() == 1) {
    do_import(uid_values.front());
  } else {
    if (!toolbox_push_resource("saves_import_user.xml")) {
      LOG_ERROR("onpress_saves: toolbox_push_resource(saves_import_user.xml) "
                "failed");
      notify("notify.saves.import.ipc_error");
    }
  }
  return OnPressResult::Consumed;
}

static OnPressResult prefix_id_import_user(OnPressContext &ctx) {
  if (ctx.id.rfind(kImportUserPrefix, 0) != 0) {
    return OnPressResult::NotMine;
  }
  ctx.dirty = false;
  const std::string uid = ctx.id.substr(std::strlen(kImportUserPrefix));
  do_import(uid);
  return OnPressResult::Consumed;
}

static const OnPressPrefixEntry kPrefix[] = {
    {kPickPrefix, prefix_id_save_pick},
    {kUsbPrefix, prefix_id_save_usb},
    {kImportPickPrefix, prefix_id_import_pick},
    {kImportUserPrefix, prefix_id_import_user},
};

} // namespace

const OnPressPrefixEntry *onpress_saves_prefix(size_t *count) {
  *count = sizeof(kPrefix) / sizeof(kPrefix[0]);
  return kPrefix;
}
