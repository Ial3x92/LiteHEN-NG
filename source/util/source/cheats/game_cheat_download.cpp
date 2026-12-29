/*
 * Download dei trucchi di UN solo gioco (titleId + versione).
 *
 * Usa libcurl con i certificati radice inclusi nel payload (verifica completa
 * del server), come fa OnionHEN.
 * Scarica solo l'elenco dei file e i file che corrispondono al gioco.
 */
#include "cheats/game_cheat_download.hpp"

#include "cheats/cheat_repository.hpp"
#include "cheats/runtime.h"
#include "litehen_cjson.hpp"

#include <litehen/log.h>

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#if !defined(LITEHEN_HOST_TEST)
#include <curl/curl.h>

extern "C" {
/* Pacchetto di certificati radice incluso nel payload (come in OnionHEN). */
__asm__(
    ".pushsection .rodata\n"
    ".balign 1\n"
    ".global litehen_dl_ca_bundle_start\n"
    "litehen_dl_ca_bundle_start:\n"
    ".incbin \"" LITEHEN_CURL_CA_BUNDLE "\"\n"
    ".global litehen_dl_ca_bundle_end\n"
    "litehen_dl_ca_bundle_end:\n"
    ".popsection\n");
extern const unsigned char litehen_dl_ca_bundle_start[];
extern const unsigned char litehen_dl_ca_bundle_end[];
int sceNetInit(void);
}
#endif

namespace litehen::cheats {

const char *game_cheat_download_status_name(GameCheatDownloadStatus status) {
  switch (status) {
  case GameCheatDownloadStatus::Ok:
    return "ok";
  case GameCheatDownloadStatus::NotFound:
    return "not_found";
  case GameCheatDownloadStatus::Network:
    return "network";
  case GameCheatDownloadStatus::Io:
    return "io";
  case GameCheatDownloadStatus::Rejected:
    return "rejected";
  case GameCheatDownloadStatus::Unsupported:
    return "unsupported";
  }
  return "unknown";
}

#if defined(LITEHEN_HOST_TEST)

GameCheatDownloadResult download_game_cheats(const std::string &,
                                             const std::string &) {
  return {};
}

#else

namespace {

constexpr const char *kTreeUrl =
    "https://api.github.com/repos/TeeKay87/HEN-Cheats-Collection/git/trees/"
    "master?recursive=1";
constexpr const char *kTreeUrlPrefix =
    "https://api.github.com/repos/TeeKay87/HEN-Cheats-Collection/";
constexpr const char *kRawBase =
    "https://raw.githubusercontent.com/TeeKay87/HEN-Cheats-Collection/master/";
constexpr size_t kMaxListBytes = 6u * 1024u * 1024u;
constexpr size_t kMaxFileBytes = 4u * 1024u * 1024u;
constexpr size_t kMaxFiles = 16;

struct Sink {
  std::string *body = nullptr;
  FILE *file = nullptr;
  size_t total = 0;
  size_t max_bytes = 0;
  bool failed = false;
};

extern "C" size_t litehen_dl_write(char *ptr, size_t size, size_t nmemb,
                                   void *userdata) {
  auto *sink = static_cast<Sink *>(userdata);
  const size_t n = size * nmemb;
  if (!sink)
    return n;
  if (sink->total > sink->max_bytes || n > sink->max_bytes - sink->total) {
    sink->failed = true;
    return 0;
  }
  sink->total += n;
  if (sink->file) {
    if (std::fwrite(ptr, 1, n, sink->file) != n) {
      sink->failed = true;
      return 0;
    }
  } else if (sink->body) {
    sink->body->append(ptr, n);
  }
  return n;
}

bool ensure_curl() {
  static int state = 0;
  if (state != 0)
    return state > 0;
  (void)sceNetInit(); /* già inizializzata da altri moduli: ignora l'esito */
  const CURLcode rc = curl_global_init(CURL_GLOBAL_DEFAULT);
  if (rc != CURLE_OK) {
    LOG_ERROR("cheat dl: curl_global_init %s (%d)", curl_easy_strerror(rc),
              static_cast<int>(rc));
    state = -1;
    return false;
  }
  state = 1;
  return true;
}

/** Client HTTPS (libcurl + certificati radice inclusi, verifica completa). */
class SystemHttp {
public:
  bool open() { return ensure_curl(); }

  /**
   * GET di un URL. Con @p file scrive i dati sul file, altrimenti li accoda a
   * @p body. Restituisce lo status HTTP (200 = ok) oppure -1 se la richiesta
   * non è riuscita o supera @p max_bytes.
   */
  int get(const std::string &url, std::string *body, FILE *file,
          size_t max_bytes) {
    /* Solo il repository dei trucchi: qualsiasi altro indirizzo è rifiutato. */
    if (url.rfind(kTreeUrlPrefix, 0) != 0 && url.rfind(kRawBase, 0) != 0) {
      LOG_ERROR("cheat dl: indirizzo non consentito");
      return -1;
    }
    CURL *curl = curl_easy_init();
    if (!curl) {
      LOG_ERROR("cheat dl: curl_easy_init fallita");
      return -1;
    }
    Sink sink;
    sink.body = body;
    sink.file = file;
    sink.max_bytes = max_bytes;

    const size_t ca_size = static_cast<size_t>(
        reinterpret_cast<uintptr_t>(litehen_dl_ca_bundle_end) -
        reinterpret_cast<uintptr_t>(litehen_dl_ca_bundle_start));
    struct curl_blob ca_bundle {
      const_cast<unsigned char *>(litehen_dl_ca_bundle_start), ca_size,
          CURL_BLOB_NOCOPY
    };
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "LiteHEN");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &ca_bundle);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, litehen_dl_write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &sink);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 15000L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 90000L);

    const CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    long verify = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    if (rc == CURLE_PEER_FAILED_VERIFICATION)
      curl_easy_getinfo(curl, CURLINFO_SSL_VERIFYRESULT, &verify);
    curl_easy_cleanup(curl);

    if (rc != CURLE_OK || sink.failed) {
      LOG_ERROR("cheat dl: curl %s (%d) verify=%ld http=%ld url=%s",
                curl_easy_strerror(rc), static_cast<int>(rc), verify, code,
                url.c_str());
      return -1;
    }
    if (code != 200) {
      LOG_WARN("cheat dl: http %ld url=%s", code, url.c_str());
      return static_cast<int>(code);
    }
    return 200;
  }
};

bool valid_title_id(const std::string &tid) {
  if (tid.size() != 9)
    return false;
  for (size_t i = 0; i < 4; ++i) {
    if (!std::isalpha(static_cast<unsigned char>(tid[i])))
      return false;
  }
  for (size_t i = 4; i < 9; ++i) {
    if (!std::isdigit(static_cast<unsigned char>(tid[i])))
      return false;
  }
  return true;
}

bool valid_version(const std::string &ver) {
  if (ver.empty() || ver.size() > 15 || ver == "unknown")
    return false;
  for (char c : ver) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (!(std::isalnum(u) || c == '.' || c == '_' || c == '-'))
      return false;
  }
  return true;
}

bool safe_repo_path(const std::string &path) {
  if (path.empty() || path.size() > 200 || path.find("..") != std::string::npos)
    return false;
  for (char c : path) {
    const unsigned char u = static_cast<unsigned char>(c);
    if (!(std::isalnum(u) || c == '.' || c == '_' || c == '-' || c == '/'))
      return false;
  }
  return true;
}

std::string base_name(const std::string &path) {
  const size_t slash = path.rfind('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

struct Candidate {
  std::string path;
  std::string name;
};

/** Dall'elenco dei file del repository tiene solo quelli del gioco. */
bool pick_candidates(const std::string &tree_json, const std::string &tid,
                     const std::string &version,
                     std::vector<Candidate> &out) {
  litehen_cjson::Root root(tree_json);
  if (!root || !cJSON_IsObject(root.get()))
    return false;
  const cJSON *tree = cJSON_GetObjectItemCaseSensitive(root.get(), "tree");
  if (!cJSON_IsArray(tree))
    return false;

  char want_ver[32];
  litehen_cheat_normalize_filename_token(version.c_str(), want_ver,
                                         sizeof(want_ver));

  const cJSON *item = nullptr;
  cJSON_ArrayForEach(item, tree) {
    const cJSON *path_node = cJSON_GetObjectItemCaseSensitive(item, "path");
    const cJSON *size_node = cJSON_GetObjectItemCaseSensitive(item, "size");
    if (!cJSON_IsString(path_node) || !path_node->valuestring)
      continue;
    const std::string path = path_node->valuestring;
    if (path.rfind("cheats/", 0) != 0 || !safe_repo_path(path))
      continue;
    if (cJSON_IsNumber(size_node) && size_node->valuedouble > kMaxFileBytes)
      continue;

    const std::string name = base_name(path);
    litehen_cheat_filename_t parts{};
    if (litehen_cheat_parse_filename(name.c_str(), &parts) != 0)
      continue;
    if (strcasecmp(parts.title_id, tid.c_str()) != 0 ||
        std::strcmp(parts.version, want_ver) != 0)
      continue;
    if (out.size() >= kMaxFiles)
      break;
    out.push_back({path, name});
  }
  return true;
}

bool download_one(SystemHttp &http, const Candidate &c) {
  const std::string final_path = std::string(LITEHEN_CHEATS_DIR) + "/" + c.name;
  const std::string tmp_path = final_path + ".part";
  FILE *file = std::fopen(tmp_path.c_str(), "wb");
  if (!file) {
    LOG_ERROR("cheat dl: cannot create %s", tmp_path.c_str());
    return false;
  }
  const int status =
      http.get(std::string(kRawBase) + c.path, nullptr, file, kMaxFileBytes);
  const bool closed = std::fclose(file) == 0;
  if (status != 200 || !closed) {
    (void)unlink(tmp_path.c_str());
    return false;
  }
  if (std::rename(tmp_path.c_str(), final_path.c_str()) != 0) {
    (void)unlink(tmp_path.c_str());
    return false;
  }
  return true;
}

std::mutex g_download_mutex;

} // namespace

GameCheatDownloadResult download_game_cheats(const std::string &title_id,
                                             const std::string &version) {
  GameCheatDownloadResult result;
  std::string tid = title_id;
  for (char &c : tid)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  if (!valid_title_id(tid) || !valid_version(version)) {
    result.status = GameCheatDownloadStatus::Rejected;
    return result;
  }

  std::lock_guard<std::mutex> lock(g_download_mutex);
  LOG_INFO("cheat dl: tid=%s ver=%s", tid.c_str(), version.c_str());

  SystemHttp http;
  if (!http.open()) {
    result.status = GameCheatDownloadStatus::Network;
    return result;
  }

  std::string tree_json;
  if (http.get(kTreeUrl, &tree_json, nullptr, kMaxListBytes) != 200) {
    result.status = GameCheatDownloadStatus::Network;
    return result;
  }

  std::vector<Candidate> candidates;
  if (!pick_candidates(tree_json, tid, version, candidates)) {
    result.status = GameCheatDownloadStatus::Network;
    return result;
  }
  tree_json.clear();
  tree_json.shrink_to_fit();
  if (candidates.empty()) {
    LOG_INFO("cheat dl: nessun file online per %s %s", tid.c_str(),
             version.c_str());
    result.status = GameCheatDownloadStatus::NotFound;
    return result;
  }

  CheatRepository::ensureCheatsDir();
  for (const Candidate &c : candidates) {
    if (download_one(http, c)) {
      ++result.files;
      LOG_INFO("cheat dl: scaricato %s", c.name.c_str());
    } else {
      LOG_WARN("cheat dl: download fallito %s", c.name.c_str());
    }
  }
  result.status = result.files > 0 ? GameCheatDownloadStatus::Ok
                                   : GameCheatDownloadStatus::Network;
  return result;
}

#endif

} // namespace litehen::cheats
