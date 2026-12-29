#include <algorithm>
#include <string>
#include <vector>
#include <litehen/fs.h>
#include <litehen/log.h>
#include "cheats/cheat_repository.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <mutex>
#include <strings.h>
#include <string_view>
#include <sys/stat.h>
#include <unordered_map>
#include <unistd.h>

#include "cheats/i_cheat_parser.hpp"
#include "cheats/cheat_engine.h"
#include "cheats/runtime.h"

namespace litehen::cheats {

namespace {

struct ResolveCacheEntry {
  FileSignature directory;
  std::string path;
};

std::mutex g_resolve_cache_mutex;
std::unordered_map<std::string, ResolveCacheEntry> g_resolve_cache;

void uppercaseAscii(char *value) {
  if (value == nullptr) {
    return;
  }
  for (size_t i = 0; value[i] != '\0'; ++i) {
    value[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(value[i])));
  }
}

void lowercaseAscii(char *value) {
  if (value == nullptr) {
    return;
  }
  for (size_t i = 0; value[i] != '\0'; ++i) {
    value[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(value[i])));
  }
}

int64_t statMtimeNsec(const struct stat &st) {
#if defined(__APPLE__)
  return static_cast<int64_t>(st.st_mtimespec.tv_nsec);
#else
  return static_cast<int64_t>(st.st_mtim.tv_nsec);
#endif
}

int64_t statCtimeNsec(const struct stat &st) {
#if defined(__APPLE__)
  return static_cast<int64_t>(st.st_ctimespec.tv_nsec);
#else
  return static_cast<int64_t>(st.st_ctim.tv_nsec);
#endif
}

void fillSignature(FileSignature &out, const std::string &path,
                   const struct stat &st) {
  out.path = path;
  out.size = static_cast<uint64_t>(st.st_size);
  out.inode = static_cast<uint64_t>(st.st_ino);
  out.mtime = static_cast<int64_t>(st.st_mtime);
  out.mtime_nsec = statMtimeNsec(st);
  out.ctime = static_cast<int64_t>(st.st_ctime);
  out.ctime_nsec = statCtimeNsec(st);
}

bool readDirectorySignature(FileSignature &out) {
  struct stat st {};
  if (::stat(LITEHEN_CHEATS_DIR, &st) != 0 || !S_ISDIR(st.st_mode)) {
    return false;
  }
  fillSignature(out, LITEHEN_CHEATS_DIR, st);
  return true;
}

std::string findExactPath(const std::string &basename) {
  for (int rank = 0;; ++rank) {
    const char *extension = litehen_cheat_extension_for_rank(rank);
    if (extension == nullptr) {
      return {};
    }
    const std::string path = std::string(LITEHEN_CHEATS_DIR) + "/" + basename +
                             "." + extension;
    if (CheatRepository::fileExists(path)) {
      return path;
    }
  }
}

bool isRegularEntry(const char *directory, const struct dirent *entry) {
  if (directory == nullptr || entry == nullptr) {
    return false;
  }
#ifdef DT_DIR
  if (entry->d_type == DT_DIR) {
    return false;
  }
#endif
#ifdef DT_REG
  if (entry->d_type == DT_REG) {
    return true;
  }
#endif

  char path[512];
  const int written =
      std::snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
  if (written < 0 || static_cast<size_t>(written) >= sizeof(path)) {
    return false;
  }
  struct stat st {};
  return ::stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

struct ScannedCandidate {
  litehen_cheat_filename_t parts{};
  std::string name;
};

std::string scanMatchingPath(const char *title_id, const std::string &version,
                             std::string_view process,
                             std::string_view hash) {
  DIR *directory = ::opendir(LITEHEN_CHEATS_DIR);
  if (directory == nullptr) {
    return {};
  }

  ScannedCandidate best;
  size_t match_count = 0;
  while (const struct dirent *entry = ::readdir(directory)) {
    litehen_cheat_filename_t parts{};
    if (litehen_cheat_parse_filename(entry->d_name, &parts) < 0 ||
        strcasecmp(parts.title_id, title_id) != 0 ||
        std::strcmp(parts.version, version.c_str()) != 0 ||
        !litehen_cheat_filename_compatible(&parts, process.data(), hash.data()) ||
        !isRegularEntry(LITEHEN_CHEATS_DIR, entry)) {
      continue;
    }

    ++match_count;
    if (best.name.empty() ||
        litehen_cheat_filename_compare(&parts, entry->d_name, &best.parts,
                                     best.name.c_str(), process.data(),
                                     hash.data()) < 0) {
      best.parts = parts;
      best.name = entry->d_name;
    }
  }
  ::closedir(directory);

  if (best.name.empty()) {
    return {};
  }

  const std::string path = std::string(LITEHEN_CHEATS_DIR) + "/" + best.name;
  if (match_count > 1 && best.parts.hash[0] != '\0' && hash.empty()) {
    LOG_WARN("[repository] multiple hashed cheats for %s %s; using %s",
             title_id, version.c_str(), best.name.c_str());
  } else if (best.parts.hash[0] != '\0' || best.parts.process[0] != '\0') {
    LOG_DEBUG("[repository] using cheat %s", path.c_str());
  }
  return path;
}

std::string resolveScannedPath(const char *title_id, const std::string &version,
                               std::string_view process,
                               std::string_view hash) {
  FileSignature directory;
  if (!readDirectorySignature(directory)) {
    return {};
  }

  const std::string key = std::string(title_id) + "\n" + version + "\n" +
                          std::string(process) + "\n" + std::string(hash);
  bool cache_hit = false;
  std::string cached_path;
  {
    std::lock_guard<std::mutex> lock(g_resolve_cache_mutex);
    const auto it = g_resolve_cache.find(key);
    if (it != g_resolve_cache.end() &&
        it->second.directory.sameIdentity(directory)) {
      cache_hit = true;
      cached_path = it->second.path;
    }
  }
  if (cache_hit &&
      (cached_path.empty() || CheatRepository::fileExists(cached_path))) {
    return cached_path;
  }

  const std::string path = scanMatchingPath(title_id, version, process, hash);
  {
    std::lock_guard<std::mutex> lock(g_resolve_cache_mutex);
    g_resolve_cache[key] = {directory, path};
  }
  return path;
}

} // namespace

namespace {
std::string resolveForProcess(const game_context_t &game);
std::string resolveProcessScoped(const game_context_t &game, const char *proc);
} // namespace

std::string CheatRepository::resolvePath(const game_context_t &game) {
  std::string matched;
  return resolvePath(game, matched);
}

std::string CheatRepository::resolvePath(const game_context_t &game,
                                         std::string &matched_process) {
  matched_process = game.process_name;
  const int count = game.app_process_count < 0
                        ? 0
                        : (game.app_process_count > UTIL_MAX_APP_PROCESSES
                               ? UTIL_MAX_APP_PROCESSES
                               : game.app_process_count);

  /* 1) File che nomina un processo/modulo attivo del gioco (es. codmp.elf):
   *    vince sul file generico, che vale per l'eboot. */
  std::vector<std::string> scoped;
  if (game.process_name[0] != '\0' &&
      !litehen_cheat_is_eboot_process(game.process_name)) {
    scoped.push_back(game.process_name);
  }
  for (int i = 0; i < count; ++i) {
    const char *name = game.app_processes[i];
    if (name[0] == '\0' || litehen_cheat_is_eboot_process(name)) {
      continue;
    }
    bool known = false;
    for (const std::string &s : scoped) {
      known = known || strcasecmp(s.c_str(), name) == 0;
    }
    if (!known) {
      scoped.push_back(name);
    }
  }
  for (const std::string &name : scoped) {
    std::string path = resolveProcessScoped(game, name.c_str());
    if (!path.empty()) {
      matched_process = name;
      LOG_INFO("[repository] file per il processo %s: %s", name.c_str(),
               path.c_str());
      return path;
    }
  }

  /* 2) Comportamento di sempre: file del processo in esecuzione / generico. */
  std::string path = resolveForProcess(game);
  if (!path.empty()) {
    return path;
  }
  /* Nessun file per il processo in esecuzione: prova gli altri processi del
   * gioco (es. codmp.elf, codzm.elf) invece di restare sempre sull'eboot. */
  for (int i = 0; i < count; ++i) {
    const char *name = game.app_processes[i];
    if (name[0] == '\0' || strcasecmp(name, game.process_name) == 0) {
      continue;
    }
    game_context_t alt = game;
    std::snprintf(alt.process_name, sizeof(alt.process_name), "%s", name);
    path = resolveForProcess(alt);
    if (!path.empty()) {
      matched_process = name;
      LOG_INFO("[repository] file for process %s (running: %s)", name,
               game.process_name);
      return path;
    }
  }
  return {};
}

namespace {
std::string resolveForProcess(const game_context_t &game) {
  char title_id[sizeof(game.title_id)];
  char version[32];
  char process[sizeof(game.process_name)];
  char hash[sizeof(game.process_hash)];

  if (game.title_id[0] == '\0' || game.version[0] == '\0' ||
      std::strcmp(game.version, "unknown") == 0) {
    return {};
  }
  std::snprintf(title_id, sizeof(title_id), "%s", game.title_id);
  uppercaseAscii(title_id);
  litehen_cheat_normalize_filename_token(game.version, version, sizeof(version));
  litehen_cheat_normalize_filename_token(game.process_name, process,
                                       sizeof(process));
  litehen_cheat_normalize_filename_token(game.process_hash, hash, sizeof(hash));
  lowercaseAscii(hash);

  const std::string basename = std::string(title_id) + "_" + version;
  if (process[0] != '\0') {
    if (const std::string path = findExactPath(basename + "_" + process);
        !path.empty()) {
      return path;
    }
  }
  if (const std::string path = findExactPath(basename); !path.empty()) {
    return path;
  }
  if (hash[0] != '\0') {
    if (process[0] != '\0' && !litehen_cheat_is_eboot_process(process)) {
      if (const std::string path =
              findExactPath(basename + "_" + process + "_" + hash);
          !path.empty()) {
        return path;
      }
    } else if (const std::string path = findExactPath(basename + "_" + hash);
               !path.empty()) {
      return path;
    }
  }

  return resolveScannedPath(title_id, version, process, hash);
}

/** Solo file che nominano davvero il processo @p proc (mai quello generico). */
std::string resolveProcessScoped(const game_context_t &game, const char *proc) {
  char title_id[sizeof(game.title_id)];
  char version[32];
  char process[sizeof(game.process_name)];
  char hash[sizeof(game.process_hash)];

  if (proc == nullptr || proc[0] == '\0' || game.title_id[0] == '\0' ||
      game.version[0] == '\0' || std::strcmp(game.version, "unknown") == 0) {
    return {};
  }
  std::snprintf(title_id, sizeof(title_id), "%s", game.title_id);
  uppercaseAscii(title_id);
  litehen_cheat_normalize_filename_token(game.version, version, sizeof(version));
  litehen_cheat_normalize_filename_token(proc, process, sizeof(process));
  litehen_cheat_normalize_filename_token(game.process_hash, hash, sizeof(hash));
  lowercaseAscii(hash);

  std::string path =
      findExactPath(std::string(title_id) + "_" + version + "_" + process);
  if (path.empty()) {
    path = resolveScannedPath(title_id, version, process, hash);
  }
  if (path.empty()) {
    return {};
  }
  const size_t slash = path.rfind('/');
  const std::string name =
      slash == std::string::npos ? path : path.substr(slash + 1);
  litehen_cheat_filename_t parts{};
  if (litehen_cheat_parse_filename(name.c_str(), &parts) != 0 ||
      parts.process[0] == '\0' || strcasecmp(parts.process, proc) != 0) {
    return {};
  }
  return path;
}
} // namespace

void CheatRepository::listProcessScopedNames(const char *title_id,
                                             const char *version,
                                             std::vector<std::string> &out) {
  out.clear();
  if (title_id == nullptr || version == nullptr || version[0] == '\0' ||
      std::strcmp(version, "unknown") == 0) {
    return;
  }
  char want[32];
  litehen_cheat_normalize_filename_token(version, want, sizeof(want));

  DIR *directory = ::opendir(LITEHEN_CHEATS_DIR);
  if (directory == nullptr) {
    return;
  }
  while (const struct dirent *entry = ::readdir(directory)) {
    litehen_cheat_filename_t parts{};
    if (litehen_cheat_parse_filename(entry->d_name, &parts) != 0 ||
        strcasecmp(parts.title_id, title_id) != 0 ||
        std::strcmp(parts.version, want) != 0 || parts.process[0] == '\0' ||
        litehen_cheat_is_eboot_process(parts.process)) {
      continue;
    }
    bool known = false;
    for (const std::string &s : out) {
      known = known || strcasecmp(s.c_str(), parts.process) == 0;
    }
    if (!known) {
      out.push_back(parts.process);
    }
  }
  ::closedir(directory);
}

std::vector<std::string>
CheatRepository::expandHashedSiblings(const std::string &path) {
  std::vector<std::string> out;
  const size_t slash = path.rfind('/');
  const std::string name =
      slash == std::string::npos ? path : path.substr(slash + 1);
  litehen_cheat_filename_t base{};
  if (litehen_cheat_parse_filename(name.c_str(), &base) != 0 ||
      base.hash[0] == '\0') {
    out.push_back(path);
    return out;
  }

  /* Senza nome di processo (o eboot) e' lo stesso processo di default. */
  auto same_process = [](const char *a, const char *b) {
    const bool a_default = a[0] == '\0' || litehen_cheat_is_eboot_process(a);
    const bool b_default = b[0] == '\0' || litehen_cheat_is_eboot_process(b);
    if (a_default || b_default) {
      return a_default && b_default;
    }
    return strcasecmp(a, b) == 0;
  };

  std::vector<std::string> names;
  DIR *directory = ::opendir(LITEHEN_CHEATS_DIR);
  if (directory == nullptr) {
    out.push_back(path);
    return out;
  }
  while (const struct dirent *entry = ::readdir(directory)) {
    litehen_cheat_filename_t parts{};
    if (litehen_cheat_parse_filename(entry->d_name, &parts) != 0 ||
        parts.hash[0] == '\0' ||
        strcasecmp(parts.title_id, base.title_id) != 0 ||
        std::strcmp(parts.version, base.version) != 0 ||
        !same_process(parts.process, base.process) ||
        !isRegularEntry(LITEHEN_CHEATS_DIR, entry)) {
      continue;
    }
    names.emplace_back(entry->d_name);
  }
  ::closedir(directory);

  std::sort(names.begin(), names.end());
  if (names.size() > kMaxMergedFiles) {
    names.resize(kMaxMergedFiles);
  }
  for (const std::string &n : names) {
    out.push_back(std::string(LITEHEN_CHEATS_DIR) + "/" + n);
  }
  if (out.empty()) {
    out.push_back(path);
  }
  return out;
}

int CheatRepository::deleteGameFiles(const std::string &title_id,
                                     const std::string &version) {
  auto valid_token = [](const std::string &v, size_t max_len) {
    if (v.empty() || v.size() > max_len) {
      return false;
    }
    for (char c : v) {
      const unsigned char u = static_cast<unsigned char>(c);
      if (!(std::isalnum(u) || c == '.' || c == '_' || c == '-')) {
        return false;
      }
    }
    return v.find("..") == std::string::npos;
  };
  if (!valid_token(title_id, 16) || !valid_token(version, 15) ||
      version == "unknown") {
    return -1;
  }
  char want_ver[32];
  litehen_cheat_normalize_filename_token(version.c_str(), want_ver,
                                         sizeof(want_ver));

  DIR *directory = ::opendir(LITEHEN_CHEATS_DIR);
  if (directory == nullptr) {
    return 0;
  }
  std::vector<std::string> doomed;
  while (const struct dirent *entry = ::readdir(directory)) {
    litehen_cheat_filename_t parts{};
    if (litehen_cheat_parse_filename(entry->d_name, &parts) != 0 ||
        strcasecmp(parts.title_id, title_id.c_str()) != 0 ||
        std::strcmp(parts.version, want_ver) != 0 ||
        !isRegularEntry(LITEHEN_CHEATS_DIR, entry)) {
      continue;
    }
    doomed.emplace_back(entry->d_name);
  }
  ::closedir(directory);

  int removed = 0;
  for (const std::string &name : doomed) {
    const std::string path = std::string(LITEHEN_CHEATS_DIR) + "/" + name;
    if (::unlink(path.c_str()) == 0) {
      ++removed;
      LOG_INFO("[repository] eliminato %s", path.c_str());
    } else {
      LOG_WARN("[repository] impossibile eliminare %s", path.c_str());
    }
  }
  return removed;
}

bool CheatRepository::fileExists(const std::string &path) {
  return !path.empty() && if_exists(path.c_str());
}

bool CheatRepository::statSignature(const std::string &path,
                                    FileSignature &out) {
  struct stat st {};
  if (::stat(path.c_str(), &st) != 0) {
    return false;
  }
  fillSignature(out, path, st);
  return true;
}

int CheatRepository::loadFile(const std::string &path, litehen_cheat_file_t &out) {
  return CheatParserFactory::loadFile(path, out);
}

void CheatRepository::ensureCheatsDir() {
  ::mkdir(LITEHEN_DATA_ROOT, 0777);
  ::mkdir(LITEHEN_CHEATS_DIR, 0777);
  ::mkdir(LITEHEN_PLUGINS_DIR, 0777);
}

int CheatRepository::flattenInstallTree(const std::string &root,
                                        litehen_cheat_progress_fn progress,
                                        void *progress_user,
                                        litehen_cheat_cancel_fn should_cancel,
                                        void *cancel_user) {
  return litehen_cheat_flatten_install_tree_cancellable(
      root.c_str(), progress, progress_user, should_cancel, cancel_user);
}

} // namespace litehen::cheats
