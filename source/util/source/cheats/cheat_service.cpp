#include <litehen/log.h>
#include <memory>
#include "cheats/cheat_service.hpp"

#include "litehen_cjson.hpp"

#include <cstdio>
#include <strings.h>
#include <string>
#include <vector>
#include <cstring>
#include <fstream>

extern "C" {
int sceKernelGetProcessName(int pid, char *name);
}

namespace litehen::cheats {

CheatService &CheatService::instance() {
  static CheatService svc;
  return svc;
}

CheatService::CheatService() {
  std::memset(&game_, 0, sizeof(game_));
  std::memset(&file_, 0, sizeof(file_));
  file_.master_code_id = -1;
}

CheatService::~CheatService() {
  std::lock_guard<std::mutex> lock(mu_);
  litehen_cheat_file_clear(&file_);
}

void CheatService::ensureDir() { CheatRepository::ensureCheatsDir(); }

void CheatService::onGameExec(pid_t pid, const char *title_id, int appid) {
  std::lock_guard<std::mutex> lock(mu_);
  disableEnabledLocked("game exec");
  clearFileLocked();
  has_tracked_game_ = true;
  tracked_pid_ = pid;
  std::memset(&game_, 0, sizeof(game_));
  game_.pid = pid;
  game_.appid = appid;
  if (title_id) {
    std::snprintf(game_.title_id, sizeof(game_.title_id), "%s", title_id);
  }
  LOG_INFO("[service] cheat track exec title=%s pid=%d",
               title_id ? title_id : "?", (int)pid);
}

void CheatService::onGameExit(pid_t pid) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!has_tracked_game_ || tracked_pid_ != pid) {
    return;
  }
  LOG_INFO("[service] cheat track exit title=%s pid=%d", game_.title_id,
               (int)pid);
  has_tracked_game_ = false;
  tracked_pid_ = 0;
  disableEnabledLocked("game exit");
  clearFileLocked();
  std::memset(&game_, 0, sizeof(game_));
}

int CheatService::fillGame(game_context_t &game, const std::string &title_id,
                           const std::string &version, int pid, int appid) {
  if (title_id.empty()) {
    return -1;
  }
  std::memset(&game, 0, sizeof(game));
  std::snprintf(game.title_id, sizeof(game.title_id), "%s", title_id.c_str());
  game.pid = pid;
  game.appid = appid;
  util_game_platform_from_title_id(title_id.c_str(), game.platform,
                                   sizeof(game.platform));

  if (!version.empty() && version != "unknown") {
    std::snprintf(game.version, sizeof(game.version), "%s", version.c_str());
  } else if (util_resolve_game_version(title_id.c_str(), game.version,
                                       sizeof(game.version)) < 0) {
    std::snprintf(game.version, sizeof(game.version), "unknown");
  }

  /* L'elenco dei trucchi arriva senza pid/appid: se il gioco e' aperto lo
   * recuperiamo da qui, cosi' sappiamo quale processo e' attivo. */
  game_context_t live{};
  const bool live_ok =
      util_get_running_bigapp(&live) == 0 && title_id == live.title_id;
  if (pid > 0 || live_ok) {
    if (live_ok) {
      std::snprintf(game.process_name, sizeof(game.process_name), "%s",
                    live.process_name);
      if (game.appid == 0) {
        game.appid = live.appid;
      }
      if (game.pid <= 0) {
        game.pid = live.pid;
      }
    } else {
      sceKernelGetProcessName(pid, game.process_name);
    }
    game.app_process_count = util_list_app_process_names(
        game.appid, game.app_processes, UTIL_MAX_APP_PROCESSES);

    /* File con un nome di processo (es. codmp.elf): se quel nome e' un
     * processo o un modulo attivo del gioco, lo aggiunge all'elenco. */
    std::vector<std::string> wanted;
    CheatRepository::listProcessScopedNames(game.title_id, game.version,
                                            wanted);
    for (const std::string &name : wanted) {
      bool known = false;
      for (int i = 0; i < game.app_process_count; ++i) {
        known = known || strcasecmp(game.app_processes[i], name.c_str()) == 0;
      }
      if (known || game.app_process_count >= UTIL_MAX_APP_PROCESSES) {
        continue;
      }
      util_module_info_t mod{};
      pid_t where = -1;
      const bool present =
          util_find_module_in_app(game.appid, name.c_str(), &where, &mod) == 0;
      LOG_INFO("[service] file per '%s': %s", name.c_str(),
               present ? "attivo nel gioco" : "non attivo");
      if (present) {
        std::snprintf(game.app_processes[game.app_process_count++], 64, "%s",
                      name.c_str());
      }
    }
    LOG_INFO("[service] gioco aperto: titolo=%s versione=%s processo=%s "
             "appid=%d processi_attivi=%d",
             game.title_id, game.version, game.process_name, game.appid,
             game.app_process_count);
  }
  return 0;
}

void CheatService::disableEnabledLocked(const char *reason) {
  if (!loaded_) {
    return;
  }
  for (size_t i = 0; i < file_.cheat_count; ++i) {
    if (!file_.cheats[i].enabled) {
      continue;
    }
    std::string status;
    if (applier_.toggle(game_, file_, static_cast<int>(i), status) < 0) {
      LOG_WARN("[service] disable stale cheat %zu (%s): %s", i,
                   reason ? reason : "?", status.c_str());
    }
  }
}

void CheatService::clearFileLocked() {
  litehen_cheat_file_clear(&file_);
  loaded_ = false;
  sigs_.clear();
  sections_.clear();
}

int CheatService::refreshLocked(const game_context_t &game) {
  const bool same_title =
      loaded_ && std::strcmp(game_.title_id, game.title_id) == 0;

  /* onGameExec()/onGameExit() exist to clear stale "enabled" state between
   * sessions, but nothing in the daemon actually calls them -- so without
   * this check, re-opening the same title reuses file_ as left by the
   * previous (now-dead) process: the list still reports last session's
   * cheats as enabled even though their patches were never re-applied to
   * the new pid. Mirror the pid-mismatch reset cheat_applier::toggle()
   * already does when it notices this (so a manual re-toggle self-heals),
   * but do it here too, proactively, so the toggle the user sees before
   * touching anything reflects reality: off, because nothing has actually
   * been written into this process yet.
   *
   * This must run before branching into the fast/slow path below: the
   * fast path only triggers while the game's version is still unresolved
   * ('' or "unknown"), but by the time the UI actually asks for the list
   * the version is normally already known, so it falls into the slow path
   * instead -- which, when the cheat file on disk hasn't changed, skips
   * the reload and would otherwise leave the stale "enabled" flags
   * untouched. */
  if (same_title && game.pid > 0 && file_.last_applied_pid != 0 &&
      file_.last_applied_pid != static_cast<pid_t>(game.pid)) {
    for (size_t i = 0; i < file_.cheat_count; ++i) {
      file_.cheats[i].enabled = false;
    }
    file_.master_code_id = -1;
    file_.last_applied_pid = 0;
  }

  if (loaded_ && !sigs_.empty() && same_title &&
      (game.version[0] == '\0' || std::strcmp(game.version, "unknown") == 0)) {
    game_.pid = game.pid;
    game_.appid = game.appid;
    return 0;
  }

  game_ = game;
  std::string matched_process;
  const std::string path = CheatRepository::resolvePath(game, matched_process);
  if (!matched_process.empty()) {
    /* I trucchi si applicano al processo del file scelto (es. codmp.elf). */
    std::snprintf(game_.process_name, sizeof(game_.process_name), "%s",
                  matched_process.c_str());
  }
  if (path.empty() || !CheatRepository::fileExists(path)) {
    LOG_INFO("[service] nessun file trucchi: titolo=%s versione=%s "
             "processo=%s processi_gioco=%d",
             game.title_id, game.version, game.process_name,
             game.app_process_count);
    for (int i = 0; i < game.app_process_count && i < UTIL_MAX_APP_PROCESSES;
         ++i) {
      LOG_INFO("[service]   processo del gioco: %s", game.app_processes[i]);
    }
    disableEnabledLocked("path unresolved");
    clearFileLocked();
    return -1;
  }

  /* Un file con il codice finale (TITOLO_VERSIONE_CODICE.ext): si leggono
   * anche gli altri file dello stesso gioco e versione che hanno il codice. */
  std::vector<std::string> paths;
  std::vector<FileSignature> sigs;
  for (const std::string &candidate :
       CheatRepository::expandHashedSiblings(path)) {
    FileSignature sig;
    if (CheatRepository::statSignature(candidate, sig)) {
      paths.push_back(candidate);
      sigs.push_back(std::move(sig));
    }
  }
  if (paths.empty()) {
    disableEnabledLocked("stat failed");
    clearFileLocked();
    return -1;
  }

  if (!loaded_ || sigs != sigs_) {
    disableEnabledLocked("reload");
    litehen_cheat_file_clear(&file_);
    sections_.clear();
    if (!loadMergedLocked(paths)) {
      clearFileLocked();
      return -1;
    }
    sigs_ = std::move(sigs);
    loaded_ = true;
    LOG_INFO("[service] loaded %zu file, cheats=%zu processo=%s",
             paths.size(), file_.cheat_count, game_.process_name);
  }
  return 0;
}

bool CheatService::loadMergedLocked(const std::vector<std::string> &paths) {
  bool have_any = false;
  for (const std::string &path : paths) {
    litehen_cheat_file_t one{};
    one.master_code_id = -1;
    if (CheatRepository::loadFile(path, one) < 0) {
      LOG_WARN("[service] file trucchi non valido: %s", path.c_str());
      litehen_cheat_file_clear(&one);
      continue;
    }

    Section section;
    section.start = have_any ? file_.cheat_count : 0;
    section.count = one.cheat_count;
    for (size_t a = 0; a < one.author_count; ++a) {
      if (!section.title.empty()) {
        section.title += ", ";
      }
      section.title += one.authors[a];
    }
    if (section.title.empty()) {
      const size_t slash = path.rfind('/');
      section.title = slash == std::string::npos ? path : path.substr(slash + 1);
    }

    if (!have_any) {
      /* Primo file: identico al comportamento con un solo file. */
      file_ = one;
      std::memset(&one, 0, sizeof(one));
      one.master_code_id = -1;
      have_any = true;
    } else {
      for (size_t a = 0; a < one.author_count; ++a) {
        litehen_cheat_file_add_author(&file_, one.authors[a]);
      }
      bool ok = true;
      for (size_t j = 0; j < one.cheat_count && ok; ++j) {
        if (litehen_cheat_file_ensure_cheat(&file_) < 0) {
          ok = false;
          break;
        }
        file_.cheats[file_.cheat_count++] = one.cheats[j];
        std::memset(&one.cheats[j], 0, sizeof(one.cheats[j]));
      }
      litehen_cheat_file_clear(&one);
      if (!ok) {
        return false;
      }
    }
    sections_.push_back(std::move(section));
    litehen_cheat_file_clear(&one);
  }
  return have_any;
}

int CheatService::writeListJson(const std::string &out_path) const {
  cJSON *root = cJSON_CreateObject();
  cJSON *authors = nullptr;
  cJSON *cheats = nullptr;
  if (!root || !cJSON_AddStringToObject(root, "name", file_.name) ||
      !(authors = cJSON_AddArrayToObject(root, "authors")) ||
      !(cheats = cJSON_AddArrayToObject(root, "cheats"))) {
    cJSON_Delete(root);
    return -1;
  }

  for (size_t a = 0; a < file_.author_count; ++a) {
    cJSON *author = cJSON_CreateString(file_.authors[a]);
    if (!author || !cJSON_AddItemToArray(authors, author)) {
      cJSON_Delete(author);
      cJSON_Delete(root);
      return -1;
    }
  }

  for (size_t i = 0; i < file_.cheat_count; ++i) {
    cJSON *cheat = cJSON_CreateObject();
    if (!cheat || !cJSON_AddItemToArray(cheats, cheat)) {
      cJSON_Delete(cheat);
      cJSON_Delete(root);
      return -1;
    }
    if (!cJSON_AddStringToObject(cheat, "name", file_.cheats[i].name) ||
        !cJSON_AddNumberToObject(cheat, "id", i) ||
        !cJSON_AddBoolToObject(cheat, "enabled", file_.cheats[i].enabled) ||
        !cJSON_AddStringToObject(cheat, "description",
                                 file_.cheats[i].description)) {
      cJSON_Delete(root);
      return -1;
    }
  }

  if (sections_.size() > 1) {
    cJSON *sections = cJSON_AddArrayToObject(root, "sections");
    if (!sections) {
      cJSON_Delete(root);
      return -1;
    }
    for (const Section &sec : sections_) {
      cJSON *item = cJSON_CreateObject();
      if (!item || !cJSON_AddItemToArray(sections, item)) {
        cJSON_Delete(item);
        cJSON_Delete(root);
        return -1;
      }
      if (!cJSON_AddStringToObject(item, "title", sec.title.c_str()) ||
          !cJSON_AddNumberToObject(item, "start",
                                   static_cast<double>(sec.start)) ||
          !cJSON_AddNumberToObject(item, "count",
                                   static_cast<double>(sec.count))) {
        cJSON_Delete(root);
        return -1;
      }
    }
  }

  const std::string body = litehen_cjson::print_owned(root);
  if (body.empty()) {
    return -1;
  }
  std::ofstream ofs(out_path, std::ios::trunc);
  if (!ofs) {
    return -1;
  }
  ofs.write(body.data(), static_cast<std::streamsize>(body.size()));
  return ofs.good() ? 0 : -1;
}

int CheatService::exportList(const std::string &title_id,
                             const std::string &version, int pid, int appid,
                             const std::string &out_path) {
  game_context_t game{};
  if (fillGame(game, title_id, version, pid, appid) < 0) {
    return -1;
  }
  std::lock_guard<std::mutex> lock(mu_);
  if (refreshLocked(game) < 0) {
    return -1;
  }
  return writeListJson(out_path);
}

int CheatService::toggle(int pid, int appid, const std::string &title_id,
                         const std::string &version, int index,
                         std::string &status) {
  game_context_t game{};
  status.clear();
  if (fillGame(game, title_id, version, pid, appid) < 0) {
    status = "invalid game context";
    return -1;
  }
  if (pid > 0) {
    game.pid = pid;
  }
  if (appid != 0) {
    game.appid = appid;
  }

  std::lock_guard<std::mutex> lock(mu_);
  if (refreshLocked(game) < 0) {
    status = "unable to load cheat file";
    return -1;
  }
  if (index < 0 || static_cast<size_t>(index) >= file_.cheat_count) {
    status = "invalid cheat index";
    return -1;
  }
  game_.pid = game.pid;
  game_.appid = game.appid;
  return applier_.toggle(game_, file_, index, status);
}

} // namespace litehen::cheats
