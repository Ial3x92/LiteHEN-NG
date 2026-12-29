#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "cheats/cheat_engine.h"
#include "cheats/runtime.h"
#include "util_platform.h"

namespace litehen::cheats {

struct FileSignature {
  std::string path;
  uint64_t size = 0;
  uint64_t inode = 0;
  int64_t mtime = 0;
  int64_t mtime_nsec = 0;
  int64_t ctime = 0;
  int64_t ctime_nsec = 0;

  bool sameIdentity(const FileSignature &o) const {
    return size == o.size && inode == o.inode && mtime == o.mtime &&
           mtime_nsec == o.mtime_nsec && ctime == o.ctime &&
           ctime_nsec == o.ctime_nsec;
  }
  bool operator==(const FileSignature &o) const {
    return path == o.path && sameIdentity(o);
  }
  bool operator!=(const FileSignature &o) const { return !(*this == o); }
};

/**
 * Resolves flat cheat paths and loads format-specific files
 * via CheatParserFactory (Strategy: json / shn / mc4 / ShnExt).
 */
class CheatRepository {
public:
  /**
   * Resolve an existing cheat file for title + version + process + optional
   * hash. Names are TITLEID_VERSION[_PROCESS][_HASH].ext.
   *
   * Process-scoped files win over generic TITLE_VERSION.ext. Hashed
   * collection names are used when no exact name exists; an exact process
   * hash wins when game.process_hash is set.
   */
  static std::string resolvePath(const game_context_t &game);

  /**
   * Come resolvePath(), ma se per il processo in esecuzione non c'e' nessun
   * file prova gli altri processi del gioco (game.app_processes). In
   * @p matched_process mette il processo a cui appartiene il file scelto, cosi'
   * i trucchi vengono applicati a quel processo (es. codmp.elf) e non
   * sempre all'eboot.
   */
  static std::string resolvePath(const game_context_t &game,
                                 std::string &matched_process);

  /**
   * Nomi di processo/modulo (es. codmp.elf) citati dai file di questo titolo e
   * versione. Esclude eboot e i file senza nome di processo.
   */
  static void listProcessScopedNames(const char *title_id, const char *version,
                                     std::vector<std::string> &out);

  /**
   * Se @p path e' un file con il codice finale di 8 esadecimali
   * (TITOLO_VERSIONE[_PROCESSO]_CODICE.ext) restituisce tutti i file dello
   * stesso titolo, versione e processo che hanno un codice finale (al massimo
   * kMaxMergedFiles), in ordine di nome; i file di un altro processo (es.
   * codmp.elf contro codzm.elf) non sono inclusi. Altrimenti restituisce solo
   * @p path.
   */
  static std::vector<std::string> expandHashedSiblings(const std::string &path);
  static constexpr size_t kMaxMergedFiles = 16;

  /**
   * Elimina tutti i file dei trucchi dello stesso titolo e della stessa
   * versione (qualsiasi nome valido: con codice finale, senza, con processo).
   * Non tocca altri giochi o altre versioni. Restituisce il numero di file
   * eliminati, oppure -1 se titolo o versione non sono validi.
   */
  static int deleteGameFiles(const std::string &title_id,
                             const std::string &version);

  static bool fileExists(const std::string &path);
  static bool statSignature(const std::string &path, FileSignature &out);

  /** Load path into out (clears out first). 0 = ok. */
  static int loadFile(const std::string &path, litehen_cheat_file_t &out);

  static void ensureCheatsDir();
  /** Flatten nested repo tree into LITEHEN_CHEATS_DIR. */
  static int flattenInstallTree(const std::string &root,
                                litehen_cheat_progress_fn progress,
                                void *progress_user,
                                litehen_cheat_cancel_fn should_cancel,
                                void *cancel_user);
};

} // namespace litehen::cheats
