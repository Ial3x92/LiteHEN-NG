/* Copyright (C) 2026 LiteHEN contributors — see saves_service.hpp */
#include "saves/saves_service.hpp"
#include <cstdlib>
#include "saves/save_owner.hpp"
#include "saves/save_mount.hpp"

#include <litehen/log.h>
#include "litehen_cjson.hpp"
#include "sfo.hpp"

#include <sqlite3.h>
#include <miniz.h>

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace litehen::saves {
namespace {

constexpr const char *kUserHomeRoot = "/user/home";
constexpr const char *kSavedataDbFmt =
    "/system_data/savedata_prospero/%s/db/user/savedata.db";
constexpr int kUsbSlots = 4; /* PS5 has 4 physical USB ports: usb0..usb3 */
/* An encrypted save image this large is almost certainly not a real save;
 * refuse rather than fill a USB stick with garbage. */
constexpr long long kMaxImageBytes = 2LL * 1024 * 1024 * 1024;
/* A game with more save slots/files than this is almost certainly not a
 * real game; refuse rather than zip an unbounded number of files. */
constexpr int kMaxFilesPerGame = 256;
constexpr const char *kSaveFilePrefix = "sdimg_";

bool is_hex8(const std::string &s) {
  if (s.size() != 8)
    return false;
  for (char c : s) {
    if (!std::isxdigit(static_cast<unsigned char>(c)))
      return false;
  }
  return true;
}

/* Conservative allowlist: enough for every real title_id/dir_name seen in
 * the wild, and safe to drop into a filesystem path. `allow_dot` additionally
 * admits '.', for the save-file-name case below only: some titles' slot
 * files carry a real extension (e.g. "AS-000.sav"), while uid/title_id must
 * never contain one. Still rejected regardless: empty, too long, or exactly
 * "." or ".." -- and since the string is always used as a single dirent
 * name (never split on '/'), allowing '.' elsewhere in it cannot enable a
 * "../" path escape. */
bool is_safe_component(const std::string &s, size_t max_len,
                        bool allow_dot = false) {
  if (s.empty() || s.size() > max_len)
    return false;
  if (s == "." || s == "..")
    return false;
  for (char c : s) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (!std::isalnum(u) && c != '_' && c != '-' && !(allow_dot && c == '.'))
      return false;
  }
  return true;
}

/* True when `path` is a mountpoint distinct from its parent (a real mount,
 * not just an empty directory sitting where a USB would go). */
bool is_mounted(const std::string &path) {
  struct stat self_st {};
  struct stat parent_st {};
  if (stat(path.c_str(), &self_st) != 0 || !S_ISDIR(self_st.st_mode))
    return false;
  if (stat("/mnt", &parent_st) != 0)
    return false;
  return self_st.st_dev != parent_st.st_dev;
}

std::string usb_mount_path(int index) {
  return "/mnt/usb" + std::to_string(index);
}

void list_local_uids(std::vector<std::string> &out) {
  DIR *dir = opendir(kUserHomeRoot);
  if (!dir) {
    LOG_WARN("saves: cannot open %s: %s", kUserHomeRoot, strerror(errno));
    return;
  }
  while (struct dirent *entry = readdir(dir)) {
    std::string name = entry->d_name;
    if (is_hex8(name))
      out.push_back(name);
  }
  closedir(dir);
  LOG_DEBUG("saves: %zu local user id(s) found under %s", out.size(),
            kUserHomeRoot);
}

/* True when `name` is a save-image file name we are willing to touch:
 * "sdimg_" followed by the same safe character set as a dir_name, plus '.'
 * since some titles' slot files carry a real extension (e.g. "AS-000.sav"). */
bool is_save_file_name(const std::string &name) {
  if (name.rfind(kSaveFilePrefix, 0) != 0)
    return false;
  const std::string dir_part = name.substr(std::strlen(kSaveFilePrefix));
  return is_safe_component(dir_part, 64, /*allow_dot=*/true);
}

/* Lists every sdimg_* regular file directly under `dir` (one game's save
 * folder), sorted by directory order. Does not recurse. */
void list_save_files(const std::string &dir, std::vector<std::string> &out) {
  DIR *d = opendir(dir.c_str());
  if (!d)
    return;
  while (struct dirent *entry = readdir(d)) {
    const std::string name = entry->d_name;
    if (!is_save_file_name(name))
      continue;
    const std::string full = dir + "/" + name;
    struct stat st {};
    if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
      continue;
    out.push_back(name);
  }
  closedir(d);
}

/* Zips every file in `files` (plain names under `dir`) into `dst` as
 * separate stored (uncompressed) entries: the source is an encrypted
 * container and does not shrink, so there is nothing to gain from
 * compressing it, only time to lose. Stops and cleans up on the first
 * failure. Returns how many files were actually zipped. */
int zip_save_files(const std::string &dir, const std::vector<std::string> &files,
                   const std::string &dst) {
  mz_zip_archive zip{};
  if (!mz_zip_writer_init_file(&zip, dst.c_str(), 0)) {
    LOG_ERROR("saves: zip init failed dst=%s errno=%s", dst.c_str(),
              strerror(errno));
    return 0;
  }

  int zipped = 0;
  for (const std::string &name : files) {
    const std::string full = dir + "/" + name;
    const mz_bool ok = mz_zip_writer_add_file(
        &zip, name.c_str(), full.c_str(), nullptr, 0, MZ_NO_COMPRESSION);
    if (!ok) {
      LOG_ERROR("saves: zip add failed src=%s err=%s", full.c_str(),
                mz_zip_get_error_string(mz_zip_get_last_error(&zip)));
      mz_zip_writer_end(&zip);
      unlink(dst.c_str());
      return 0;
    }
    ++zipped;
  }

  if (!mz_zip_writer_finalize_archive(&zip)) {
    LOG_ERROR("saves: zip finalize failed dst=%s", dst.c_str());
    mz_zip_writer_end(&zip);
    unlink(dst.c_str());
    return 0;
  }
  mz_zip_writer_end(&zip);
  return zipped;
}

/* ── import_save() helpers ─────────────────────────────────────────────── */

/* The account a save gets re-pointed at while importing for `uid`: any
 * existing row in `uid`'s own savedata.db already carries the right
 * account id for this console, so one is read back rather than guessed. A
 * uid with no prior save at all has nothing to confirm it against. */
bool resolve_account_id(const std::string &uid, uint64_t &account_id) {
  char db_path[256];
  std::snprintf(db_path, sizeof db_path, kSavedataDbFmt, uid.c_str());
  sqlite3 *db = nullptr;
  if (sqlite3_open_v2(db_path, &db, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) {
    if (db)
      sqlite3_close(db);
    return false;
  }
  sqlite3_stmt *st = nullptr;
  bool ok = false;
  if (sqlite3_prepare_v2(
          db, "SELECT account_id FROM savedata WHERE account_id IS NOT NULL AND account_id != 0 LIMIT 1",
          -1, &st, nullptr) == SQLITE_OK) {
    if (sqlite3_step(st) == SQLITE_ROW) {
      account_id = static_cast<uint64_t>(sqlite3_column_int64(st, 0));
      ok = account_id != 0;
    }
    sqlite3_finalize(st);
  }
  sqlite3_close(db);
  return ok;
}

/* SfoReader::GetValueFor<u64> returns ~0 (all bits set), not 0, when the
 * key is absent -- a real sentinel-return footgun if used raw: writing that
 * straight into savedata.db would put a huge garbage number in the
 * blocks/system_blocks/user_param columns for any save missing one of
 * these optional keys. Treat the sentinel as "unknown" -> 0 instead. */
uint64_t sfo_u64_or_zero(SfoReader &reader, const char *key) {
  const u64 v = reader.GetValueFor<u64>(std::string(key));
  return v == ~0ULL ? 0 : static_cast<uint64_t>(v);
}

bool db_has_column(sqlite3 *db, const char *name) {
  sqlite3_stmt *st = nullptr;
  bool found = false;
  if (sqlite3_prepare_v2(db, "PRAGMA table_info(savedata)", -1, &st, nullptr) != SQLITE_OK)
    return false;
  while (sqlite3_step(st) == SQLITE_ROW) {
    const unsigned char *col = sqlite3_column_text(st, 1);
    if (col && std::strcmp(reinterpret_cast<const char *>(col), name) == 0)
      found = true;
  }
  sqlite3_finalize(st);
  return found;
}

struct SaveDbInfo {
  std::string title_id, dir_name, main_title, sub_title, detail;
  uint64_t list_param = 0;
  uint64_t blocks = 0, system_blocks = 0;
  uint64_t account_id = 0;
  uint32_t user_id = 0;
  long long size_kib = 0;
};

/* Inserts or updates this save's row in `uid`'s savedata.db. Two optional
 * columns (added on newer firmware) are detected and included only if
 * present, the same way the console's own tooling has to, since the table
 * layout differs across firmware versions. `free_blocks` is left at 0 (a
 * save shows as fully used until the Saved Data app itself remounts and
 * recomputes it -- this does not stop the save from loading). */
bool save_db_upsert(const std::string &uid, const SaveDbInfo &info, std::string &err) {
  char db_path[256];
  std::snprintf(db_path, sizeof db_path, kSavedataDbFmt, uid.c_str());
  sqlite3 *db = nullptr;
  if (sqlite3_open_v2(db_path, &db, SQLITE_OPEN_READWRITE, nullptr) != SQLITE_OK || !db) {
    err = "cannot open savedata.db";
    if (db)
      sqlite3_close(db);
    return false;
  }
  sqlite3_busy_timeout(db, 3000);

  char mtime[40];
  const time_t now = time(nullptr);
  struct tm tmv {};
  gmtime_r(&now, &tmv);
  std::strftime(mtime, sizeof mtime, "%Y-%m-%dT%H:%M:%S.00Z", &tmv);

  sqlite3_stmt *st = nullptr;
  int64_t existing_id = -1;
  if (sqlite3_prepare_v2(db, "SELECT id FROM savedata WHERE title_id=?1 AND dir_name=?2", -1,
                        &st, nullptr) == SQLITE_OK) {
    sqlite3_bind_text(st, 1, info.title_id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(st, 2, info.dir_name.c_str(), -1, SQLITE_TRANSIENT);
    if (sqlite3_step(st) == SQLITE_ROW)
      existing_id = sqlite3_column_int64(st, 0);
  }
  if (st) {
    sqlite3_finalize(st);
    st = nullptr;
  }

  const bool has_perf = db_has_column(db, "convert_performance");
  const bool has_usb_col = db_has_column(db, "account_id_in_usb_path");

  std::string sql;
  if (existing_id >= 0) {
    sql = "UPDATE savedata SET main_title=?3, sub_title=?4, detail=?5, is_broken=0, "
          "user_param=?6, blocks=?7, free_blocks=?8, size_kib=?9, mtime=?10, "
          "account_id=?11, user_id=?12, system_blocks=?13 WHERE title_id=?1 AND dir_name=?2";
  } else {
    sql = "INSERT INTO savedata (title_id, dir_name, main_title, sub_title, detail, "
          "tmp_dir_name, is_broken, user_param, blocks, free_blocks, size_kib, mtime, "
          "fake_broken, account_id, user_id, faked_owner, cloud_icon_url, cloud_revision, "
          "game_title_id, system_blocks";
    if (has_perf)
      sql += ", convert_performance";
    if (has_usb_col)
      sql += ", account_id_in_usb_path";
    sql += ") VALUES (?1, ?2, ?3, ?4, ?5, '', 0, ?6, ?7, ?8, ?9, ?10, 0, ?11, ?12, 0, '', 0, ?1, ?13";
    if (has_perf)
      sql += ", 0";
    if (has_usb_col)
      sql += ", '0000000000000000'";
    sql += ")";
  }

  if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) {
    err = sqlite3_errmsg(db);
    sqlite3_close(db);
    return false;
  }
  sqlite3_bind_text(st, 1, info.title_id.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 2, info.dir_name.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 3, info.main_title.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 4, info.sub_title.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_text(st, 5, info.detail.c_str(), -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(st, 6, static_cast<int64_t>(info.list_param));
  sqlite3_bind_int64(st, 7, static_cast<int64_t>(info.blocks));
  sqlite3_bind_int64(st, 8, 0);
  sqlite3_bind_int64(st, 9, info.size_kib);
  sqlite3_bind_text(st, 10, mtime, -1, SQLITE_TRANSIENT);
  sqlite3_bind_int64(st, 11, static_cast<int64_t>(info.account_id));
  sqlite3_bind_int64(st, 12, static_cast<int64_t>(info.user_id));
  sqlite3_bind_int64(st, 13, static_cast<int64_t>(info.system_blocks));
  const bool ok = sqlite3_step(st) == SQLITE_DONE;
  if (!ok)
    err = sqlite3_errmsg(db);
  sqlite3_finalize(st);
  sqlite3_close(db);
  return ok;
}

} // namespace

int list_saves_json(std::string &out_json) {
  cJSON *arr = cJSON_CreateArray();
  if (!arr)
    return -1;

  std::vector<std::string> uids;
  list_local_uids(uids);

  for (const std::string &uid : uids) {
    char db_path[256];
    std::snprintf(db_path, sizeof db_path, kSavedataDbFmt, uid.c_str());

    sqlite3 *db = nullptr;
    const int open_rc =
        sqlite3_open_v2(db_path, &db, SQLITE_OPEN_READONLY, nullptr);
    if (open_rc != SQLITE_OK) {
      /* SQLITE_CANTOPEN (no db for this user yet) is normal and not logged;
       * anything else (corrupt db, permission denied) is worth a line. */
      if (open_rc != SQLITE_CANTOPEN) {
        LOG_WARN("saves: sqlite3_open_v2 %s rc=%d (%s)", db_path, open_rc,
                  db ? sqlite3_errmsg(db) : "no handle");
      } else {
        LOG_DEBUG("saves: no savedata.db for uid=%s", uid.c_str());
      }
      if (db)
        sqlite3_close(db);
      continue;
    }

    /* One game (title_id) can have several save slots/files (several
     * dir_name rows). Group by title_id here: the UI picks a game, not a
     * single slot, and export_save() below sends every slot it has. */
    sqlite3_stmt *st = nullptr;
    const char *sql =
        "SELECT title_id, dir_name, main_title FROM savedata";
    const int prep_rc = sqlite3_prepare_v2(db, sql, -1, &st, nullptr);
    if (prep_rc == SQLITE_OK) {
      std::vector<std::string> order; /* first-seen title_id order */
      std::unordered_map<std::string, std::string> titles; /* tid -> title */
      int rows = 0;
      while (sqlite3_step(st) == SQLITE_ROW) {
        const unsigned char *tid = sqlite3_column_text(st, 0);
        const unsigned char *dir = sqlite3_column_text(st, 1);
        const unsigned char *title = sqlite3_column_text(st, 2);
        if (!tid || !dir) {
          LOG_WARN("saves: skipping row with null title_id/dir_name uid=%s",
                    uid.c_str());
          continue;
        }
        const std::string tid_str = reinterpret_cast<const char *>(tid);
        if (titles.find(tid_str) == titles.end()) {
          order.push_back(tid_str);
          titles[tid_str] =
              title ? reinterpret_cast<const char *>(title) : "";
        }
        ++rows;
      }
      sqlite3_finalize(st);
      LOG_DEBUG("saves: uid=%s %d row(s), %zu distinct game(s)", uid.c_str(),
                rows, order.size());

      /* Count actual sdimg_* files on disk, not db rows: the db can be
       * stale (a slot deleted outside of what wrote the db, for example),
       * and this must match exactly what export_save() will zip. */
      for (const std::string &tid_str : order) {
        const std::string dir = std::string(kUserHomeRoot) + "/" + uid +
                                "/savedata_prospero/" + tid_str;
        std::vector<std::string> files;
        list_save_files(dir, files);
        if (files.empty()) {
          LOG_WARN("saves: uid=%s tid=%s is in savedata.db but has no "
                    "sdimg_* file on disk, skipping",
                    uid.c_str(), tid_str.c_str());
          continue;
        }
        cJSON *row = cJSON_CreateObject();
        if (!row)
          continue;
        cJSON_AddStringToObject(row, "uid", uid.c_str());
        cJSON_AddStringToObject(row, "tid", tid_str.c_str());
        cJSON_AddStringToObject(row, "title", titles[tid_str].c_str());
        cJSON_AddNumberToObject(row, "count",
                                static_cast<double>(files.size()));
        cJSON_AddItemToArray(arr, row);
      }
    } else {
      LOG_WARN("saves: sqlite3_prepare_v2 failed uid=%s rc=%d (%s)",
                uid.c_str(), prep_rc, sqlite3_errmsg(db));
    }
    sqlite3_close(db);
  }

  out_json = litehen_cjson::print_owned(arr);
  return 0;
}

int list_usb_json(std::string &out_json) {
  cJSON *arr = cJSON_CreateArray();
  if (!arr)
    return -1;
  int found = 0;
  for (int i = 0; i < kUsbSlots; ++i) {
    if (!is_mounted(usb_mount_path(i)))
      continue;
    cJSON *row = cJSON_CreateObject();
    if (!row)
      continue;
    cJSON_AddNumberToObject(row, "index", i);
    cJSON_AddItemToArray(arr, row);
    ++found;
  }
  LOG_DEBUG("saves: %d USB slot(s) mounted out of %d checked", found,
            kUsbSlots);
  out_json = litehen_cjson::print_owned(arr);
  return 0;
}

int list_import_candidates_json(std::string &out_json) {
  cJSON *arr = cJSON_CreateArray();
  if (!arr)
    return -1;
  int found = 0;
  for (int i = 0; i < kUsbSlots; ++i) {
    const std::string usb_path = usb_mount_path(i);
    if (!is_mounted(usb_path))
      continue;
    DIR *dir = opendir(usb_path.c_str());
    if (!dir) {
      LOG_WARN("saves: cannot open %s: %s", usb_path.c_str(), strerror(errno));
      continue;
    }
    while (struct dirent *entry = readdir(dir)) {
      const std::string name = entry->d_name;
      if (name.size() <= 4 || name.compare(name.size() - 4, 4, ".zip") != 0)
        continue;
      const std::string tid = name.substr(0, name.size() - 4);
      /* Only list what import_save() would actually accept as a title_id:
       * keeps this list and the real acceptance check from ever disagreeing. */
      if (!is_safe_component(tid, 32))
        continue;
      const std::string full = usb_path + "/" + name;
      struct stat st {};
      if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
        continue;

      cJSON *row = cJSON_CreateObject();
      if (!row)
        continue;
      cJSON_AddStringToObject(row, "tid", tid.c_str());
      cJSON_AddNumberToObject(row, "usb_index", i);
      cJSON_AddItemToArray(arr, row);
      ++found;
    }
    closedir(dir);
  }
  LOG_DEBUG("saves: %d importable zip(s) found across %d USB slot(s)", found,
            kUsbSlots);
  out_json = litehen_cjson::print_owned(arr);
  return 0;
}

int list_local_uids_json(std::string &out_json) {
  cJSON *arr = cJSON_CreateArray();
  if (!arr)
    return -1;
  std::vector<std::string> uids;
  list_local_uids(uids);
  for (const std::string &uid : uids) {
    cJSON *row = cJSON_CreateObject();
    if (!row)
      continue;
    cJSON_AddStringToObject(row, "uid", uid.c_str());
    cJSON_AddItemToArray(arr, row);
  }
  LOG_DEBUG("saves: %zu local uid(s) listed for import", uids.size());
  out_json = litehen_cjson::print_owned(arr);
  return 0;
}

SavesStatus export_save(const std::string &uid, const std::string &title_id,
                        int usb_index, std::string &out_msg) {
  if (!is_hex8(uid) || !is_safe_component(title_id, 32)) {
    LOG_ERROR("saves: export rejected, bad input uid=%s tid=%s", uid.c_str(),
              title_id.c_str());
    out_msg = "bad_request";
    return SavesStatus::Rejected;
  }
  if (usb_index < 0 || usb_index >= kUsbSlots) {
    LOG_ERROR("saves: export rejected, usb_index=%d out of range (0-%d)",
              usb_index, kUsbSlots - 1);
    out_msg = "bad_usb_index";
    return SavesStatus::Rejected;
  }

  const std::string usb_path = usb_mount_path(usb_index);
  if (!is_mounted(usb_path)) {
    LOG_WARN("saves: export failed, %s is not mounted", usb_path.c_str());
    out_msg = "usb_not_mounted";
    return SavesStatus::NoUsb;
  }

  const std::string dir =
      std::string(kUserHomeRoot) + "/" + uid + "/savedata_prospero/" + title_id;

  std::vector<std::string> files;
  list_save_files(dir, files);
  if (files.empty()) {
    LOG_ERROR("saves: export failed, no sdimg_* file under %s", dir.c_str());
    out_msg = "save_image_missing";
    return SavesStatus::NotFound;
  }
  if (static_cast<int>(files.size()) > kMaxFilesPerGame) {
    LOG_ERROR("saves: export rejected, %s has %zu files (max %d)",
              dir.c_str(), files.size(), kMaxFilesPerGame);
    out_msg = "too_many_files";
    return SavesStatus::Rejected;
  }

  /* Check every file's size up front, so a single oversized slot rejects
   * the whole export rather than silently zipping a partial set. */
  long long total_bytes = 0;
  for (const std::string &name : files) {
    struct stat st {};
    const std::string full = dir + "/" + name;
    if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
      LOG_ERROR("saves: export failed, stat(%s) failed: %s", full.c_str(),
                strerror(errno));
      out_msg = "save_image_missing";
      return SavesStatus::NotFound;
    }
    if (st.st_size <= 0 || st.st_size > kMaxImageBytes) {
      LOG_ERROR("saves: export failed, %s has rejected size %lld bytes",
                full.c_str(), static_cast<long long>(st.st_size));
      out_msg = "save_image_size_rejected";
      return SavesStatus::Rejected;
    }
    total_bytes += st.st_size;
  }

  const std::string zip_name = title_id + ".zip";
  const std::string dst = usb_path + "/" + zip_name;

  LOG_INFO("saves: exporting %zu file(s) from %s (%lld bytes total) -> %s",
           files.size(), dir.c_str(), total_bytes, dst.c_str());

  const int zipped = zip_save_files(dir, files, dst);
  if (zipped != static_cast<int>(files.size())) {
    /* zip_save_files already logged the specific miniz failure. */
    out_msg = "zip_failed";
    return SavesStatus::Io;
  }

  LOG_INFO("saves: export ok -> %s (%d file(s))", dst.c_str(), zipped);
  out_msg = zip_name + " (" + std::to_string(zipped) + " file)";
  return SavesStatus::Ok;
}

SavesStatus import_save(const std::string &uid, const std::string &title_id,
                        int usb_index, std::string &out_msg) {
  if (!is_hex8(uid) || !is_safe_component(title_id, 32)) {
    LOG_ERROR("saves: import rejected, bad input uid=%s tid=%s", uid.c_str(),
              title_id.c_str());
    out_msg = "bad_request";
    return SavesStatus::Rejected;
  }
  if (usb_index < 0 || usb_index >= kUsbSlots) {
    LOG_ERROR("saves: import rejected, usb_index=%d out of range (0-%d)",
              usb_index, kUsbSlots - 1);
    out_msg = "bad_usb_index";
    return SavesStatus::Rejected;
  }

  const std::string usb_path = usb_mount_path(usb_index);
  if (!is_mounted(usb_path)) {
    LOG_WARN("saves: import failed, %s is not mounted", usb_path.c_str());
    out_msg = "usb_not_mounted";
    return SavesStatus::NoUsb;
  }

  const std::string zip_src = usb_path + "/" + title_id + ".zip";
  struct stat zst {};
  if (stat(zip_src.c_str(), &zst) != 0 || !S_ISREG(zst.st_mode)) {
    LOG_ERROR("saves: import failed, %s not found", zip_src.c_str());
    out_msg = "zip_missing";
    return SavesStatus::NotFound;
  }

  /* Who the destination account is. Resolved before touching anything on
   * disk, so a uid with no prior save on this console refuses cleanly
   * rather than extracting a batch it then cannot register. */
  uint64_t dest_account_id = 0;
  if (!resolve_account_id(uid, dest_account_id)) {
    LOG_ERROR("saves: import rejected, uid=%s has no existing save to match "
              "an account against",
              uid.c_str());
    out_msg = "no_existing_account_to_match";
    return SavesStatus::Rejected;
  }
  const uint32_t dest_user_id =
      static_cast<uint32_t>(std::strtoul(uid.c_str(), nullptr, 16));
  LOG_DEBUG("saves: import uid=%s tid=%s usb=%d resolved account_id=%llu "
            "user_id=%u",
            uid.c_str(), title_id.c_str(), usb_index,
            (unsigned long long)dest_account_id, dest_user_id);

  mz_zip_archive zip;
  std::memset(&zip, 0, sizeof zip);
  if (!mz_zip_reader_init_file(&zip, zip_src.c_str(), 0)) {
    LOG_ERROR("saves: import failed, cannot open %s as a zip", zip_src.c_str());
    out_msg = "zip_open_failed";
    return SavesStatus::Io;
  }
  const mz_uint n = mz_zip_reader_get_num_files(&zip);
  if (n == 0 || n > static_cast<mz_uint>(kMaxFilesPerGame)) {
    mz_zip_reader_end(&zip);
    LOG_ERROR("saves: import rejected, %s has %u entries", zip_src.c_str(), n);
    out_msg = n == 0 ? "zip_empty" : "too_many_files";
    return SavesStatus::Rejected;
  }

  /* Every entry name is validated up front (same "sdimg_" + safe-component
   * allowlist as the export side), so a crafted zip entry can never
   * escape the staging directory via "../" or similar. */
  std::vector<std::string> entry_names;
  for (mz_uint i = 0; i < n; i++) {
    mz_zip_archive_file_stat st {};
    if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory)
      continue;
    const std::string name = st.m_filename;
    if (!is_save_file_name(name)) {
      mz_zip_reader_end(&zip);
      LOG_ERROR("saves: import rejected, unsafe entry name '%s' in %s", name.c_str(),
                zip_src.c_str());
      out_msg = "unsafe_entry_name";
      return SavesStatus::Rejected;
    }
    if (st.m_uncomp_size == 0 ||
        static_cast<long long>(st.m_uncomp_size) > kMaxImageBytes) {
      mz_zip_reader_end(&zip);
      LOG_ERROR("saves: import rejected, '%s' has rejected size %llu bytes",
                name.c_str(), (unsigned long long)st.m_uncomp_size);
      out_msg = "entry_size_rejected";
      return SavesStatus::Rejected;
    }
    entry_names.push_back(name);
  }
  if (entry_names.empty()) {
    mz_zip_reader_end(&zip);
    out_msg = "zip_empty";
    return SavesStatus::Rejected;
  }
  LOG_DEBUG("saves: import %s: %zu entr%s validated, extracting to real path",
            zip_src.c_str(), entry_names.size(),
            entry_names.size() == 1 ? "y" : "ies");

  const std::string user_dir = std::string(kUserHomeRoot) + "/" + uid;
  const std::string games_dir = user_dir + "/savedata_prospero";
  const std::string live_dir = games_dir + "/" + title_id;
  mkdir(user_dir.c_str(), 0777);
  mkdir(games_dir.c_str(), 0777);
  mkdir(live_dir.c_str(), 0777);

  /* Every sdimg_* is extracted straight to its real, final path and
   * operated on there, never in a separate staging directory: the
   * protected-block device resolves images by their real save-filesystem
   * path, and rejects (ENOENT) a file sitting anywhere else, even though
   * the file genuinely exists there as far as the regular filesystem is
   * concerned -- confirmed the hard way, on real hardware, in an earlier
   * version of this function that staged into a ".importing" directory.
   * Safety instead comes from a per-file backup: any file this import
   * would replace is renamed to "<name>.bak" first and restored on any
   * failure for that file, so a bad import can only ever replace a save
   * with itself, never leave it missing or half-written. */
  int imported = 0;
  int needs_existing_failures = 0;
  std::string first_error;
  for (const std::string &name : entry_names) {
    const std::string final_dst = live_dir + "/" + name;
    const std::string backup = final_dst + ".bak";
    bool had_existing = rename(final_dst.c_str(), backup.c_str()) == 0;
    if (!had_existing && errno != ENOENT) {
      struct stat exist_st {};
      if (stat(final_dst.c_str(), &exist_st) == 0) {
        if (first_error.empty())
          first_error = name + ": could not back up existing file before import";
        LOG_WARN("saves: import: %s", first_error.c_str());
        continue;
      }
    }

    auto fail_restore = [&](const std::string &reason) {
      unlink(final_dst.c_str());
      if (had_existing)
        rename(backup.c_str(), final_dst.c_str());
      if (reason == "needs_existing_destination_save")
        ++needs_existing_failures;
      if (first_error.empty())
        first_error = name + ": " + reason;
      LOG_WARN("saves: import: %s: %s", name.c_str(), reason.c_str());
    };

    LOG_DEBUG("saves: import %s: extracting to %s", name.c_str(),
              final_dst.c_str());
    const mz_uint idx = mz_zip_reader_locate_file(&zip, name.c_str(), nullptr, 0);
    if (idx == static_cast<mz_uint>(-1) ||
        !mz_zip_reader_extract_to_file(&zip, idx, final_dst.c_str(), 0)) {
      fail_restore("extract failed");
      continue;
    }

    LOG_DEBUG("saves: import %s: extracted, reading protected block", name.c_str());
    std::vector<uint8_t> sfo;
    const int r = read_protected_sfo(final_dst, sfo);
    if (r < 0) {
      fail_restore("protected block unreadable");
      continue;
    }
    LOG_DEBUG("saves: import %s: protected block read, r=%d sfo_bytes=%zu",
              name.c_str(), r, sfo.size());
    if (r == 1) {
      uint64_t cur_account = 0;
      uint32_t cur_user = 0;
      const bool owner_known = sfo_get_owner(sfo, cur_account, cur_user);
      if (!owner_known || cur_account != dest_account_id || cur_user != dest_user_id) {
        LOG_DEBUG("saves: import %s: re-owning (owner_known=%d)", name.c_str(),
                  owner_known);
        if (!owner_known || !sfo_set_owner(sfo, dest_account_id, dest_user_id) ||
            !write_protected_sfo(final_dst, sfo)) {
          fail_restore("could not re-own");
          continue;
        }
      }
    }
    if (r == 0) {
      /* This image keeps its param.sfo as a plain file inside the
       * encrypted container instead of a protected block (seen on some
       * firmware). There is nothing outside the container to re-own, so
       * the only way to put this save under the destination account is to
       * drop its content inside a container the console already
       * recognises as that account's: the destination's own previous save
       * for this *exact* sdimg_* name, sitting right now at `backup`.
       *
       * This check is per file, not per title: a destination account that
       * has played this game but never saved to a given slot (e.g. it has
       * "sdimg_AS-000.sav" but never created "sdimg_AS-002.sav") will hit
       * this branch for that slot alone, even while other files of the
       * same import succeed. Confirmed on real hardware (PPSA03845): a
       * partial result like 6/10 files resigned, 4/10 needing a slot the
       * destination never created, is expected and the save can still be
       * fully usable in-game -- see save_mount.hpp's header comment. */
      if (!had_existing) {
        fail_restore("needs_existing_destination_save");
        continue;
      }
      std::string resign_err;
      LOG_DEBUG("saves: import %s: no protected block, resigning via mount against "
                "the destination's existing save",
                name.c_str());
      if (!resign_via_mount_copy(backup, final_dst, resign_err)) {
        fail_restore("could not resign (no protected block): " + resign_err);
        continue;
      }
      /* `backup` now holds the destination's own save with the imported
       * content merged in (its own sce_sys untouched); it
       * becomes the final result in place of the raw, wrong-account
       * extracted file, and is no longer a backup to restore or clean up
       * later in this loop. */
      unlink(final_dst.c_str());
      if (rename(backup.c_str(), final_dst.c_str()) != 0) {
        fail_restore("could not finalize the resigned save");
        continue;
      }
      had_existing = false;
      LOG_DEBUG("saves: import %s: resigned via mount ok", name.c_str());
    }

    struct stat ist {};
    if (stat(final_dst.c_str(), &ist) != 0) {
      fail_restore("stat failed after re-own");
      continue;
    }

    SaveDbInfo info;
    info.title_id = title_id;
    info.dir_name = name.substr(std::strlen(kSaveFilePrefix));
    info.account_id = dest_account_id;
    info.user_id = dest_user_id;
    info.size_kib = static_cast<long long>(ist.st_size) / 1024;
    if (!sfo.empty()) {
      LOG_DEBUG("saves: import %s: reading sfo fields (%zu bytes)", name.c_str(),
                sfo.size());
      SfoReader reader(sfo);
      info.main_title = reader.GetValueFor<std::string>("MAINTITLE");
      LOG_DEBUG("saves: import %s: sfo MAINTITLE read ok", name.c_str());
      if (info.main_title.empty())
        info.main_title = reader.GetValueFor<std::string>("TITLE");
      info.sub_title = reader.GetValueFor<std::string>("SUBTITLE");
      info.detail = reader.GetValueFor<std::string>("DETAIL");
      LOG_DEBUG("saves: import %s: sfo text fields read ok", name.c_str());
      info.blocks = sfo_u64_or_zero(reader, "SAVEDATA_BLOCKS");
      info.system_blocks = sfo_u64_or_zero(reader, "SYSTEM_BLOCKS");
      info.list_param = sfo_u64_or_zero(reader, "SAVEDATA_LIST_PARAM");
      LOG_DEBUG("saves: import %s: sfo numeric fields read ok", name.c_str());
    }

    LOG_DEBUG("saves: import %s: upserting db row", name.c_str());
    std::string db_err;
    if (!save_db_upsert(uid, info, db_err)) {
      fail_restore("db: " + db_err);
      continue;
    }

    if (had_existing)
      unlink(backup.c_str()); /* committed: the new file replaced it for good */
    ++imported;
    LOG_DEBUG("saves: import %s: committed (imported=%d)", name.c_str(), imported);
  }
  mz_zip_reader_end(&zip);
  LOG_DEBUG("saves: import %s: loop finished, imported=%d/%zu", title_id.c_str(),
            imported, entry_names.size());

  if (imported == 0) {
    LOG_ERROR("saves: import failed entirely for %s", title_id.c_str());
    /* As with the partial-success case above, a raw "<file>:
     * needs_existing_destination_save" is meaningless to the user and reads
     * as a bug report. When every single file failed for that one reason,
     * the real story is simple: this destination profile has never played
     * (or never saved) this title at all, so there is nothing for the
     * mount-resign to attach to. The daemon has no i18n catalog (that lives
     * in shellui), so out_msg carries a stable, parseable sentinel here
     * ("<title_id>:no_existing_save") instead of hardcoded English prose;
     * shellui recognises it and shows its own translated string. Genuine
     * errors (extract failed, db error, etc.) still surface their raw
     * technical detail, since those are actual bugs worth reporting
     * precisely rather than a localized case. */
    if (needs_existing_failures == static_cast<int>(entry_names.size())) {
      out_msg = title_id + ":no_existing_save";
    } else {
      out_msg = first_error.empty() ? "nothing_imported" : first_error;
    }
    return SavesStatus::Io;
  }

  /* The exact count (including a partial result, e.g. some sdimg_* files
   * skipped with needs_existing_destination_save) is deliberately kept out
   * of out_msg from here on: out_msg is what reaches shellui/the user as
   * the "detail" of this operation, and a save that imports usable content
   * should read as a success there, not as an error with a confusing
   * fraction attached. The full breakdown stays available for debugging in
   * this log line alone. */
  LOG_INFO("saves: import %s -> %d/%zu file(s) ok", title_id.c_str(), imported,
           entry_names.size());
  out_msg = title_id;
  return SavesStatus::Ok;
}

} // namespace litehen::saves
