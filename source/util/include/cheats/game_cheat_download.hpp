#pragma once

#include <string>

namespace litehen::cheats {

enum class GameCheatDownloadStatus : int {
  Ok = 0,
  NotFound,    // nessun file online per questo gioco/versione
  Network,     // rete, TLS o risposta non valida
  Io,          // impossibile scrivere in /data/LiteHEN/cheats
  Rejected,    // titleId o versione non validi
  Unsupported, // download non disponibile in questa build
};

struct GameCheatDownloadResult {
  GameCheatDownloadStatus status = GameCheatDownloadStatus::Unsupported;
  int files = 0;
};

/**
 * Scarica solo i file dei trucchi di UN gioco (titleId + versione) dalla
 * raccolta pubblica TeeKay87/HEN-Cheats-Collection e li salva in
 * LITEHEN_CHEATS_DIR. Non scarica mai l'intera raccolta.
 */
GameCheatDownloadResult download_game_cheats(const std::string &title_id,
                                             const std::string &version);

const char *game_cheat_download_status_name(GameCheatDownloadStatus status);

} // namespace litehen::cheats
