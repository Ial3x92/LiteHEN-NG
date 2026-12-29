#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <string>
#include <sys/param.h>
#include <litehen/system_tmp.h>

#define INVAIL -1
#define CRIT_IPC_SOC LITEHEN_SYSTEM_TMP_CRIT_SOCKET
#define UTIL_IPC_SOC LITEHEN_SYSTEM_TMP_UTIL_SOCKET
#define DAEMON_BUFF_MAX 0x1000


enum class IPC_Ret : int {
  NO_ERROR = 0,
  INVALID = -1,
  // Distinct from INVALID so callers can tell "wrong daemon" from "op failed".
  OPERATION_FAILED = -2,
  DEFAULT_RET = -1337
};

/* Underlying type is unsigned: several stable opcodes use the high bit set. */
enum DaemonCommands : unsigned int {
  BREW_TEST_CONNECTION = 0x9000000u,
  BREW_RETURN_VALUE = 0x9000002u,
  BREW_REMOUNT_FOLDER,
  // Original 0x9000004. Keep the slot so released Itemzflow clients retain
  // the numeric ABI even though LiteHEN does not bundle the legacy dumper.
  BREW_UNUSED_ACTIVATE_DUMPER,
  BREW_STAT_CMD,
  BREW_CALC_DIR_SIZE,
  BREW_COPY_FILE,
  BREW_COPY_DIR,
  BREW_DELETE_DIR,
  BREW_UNUSED_1,// not used anymore but kept fopr backwards compatibility for now
  BREW_TEST_SB_FILE,
  BREW_DAEMON_PID,
  BREW_UNUSED_STORE_INSTALLER,
  BREW_UNUSED_DECRYPT_DIR,  // was BREW_DECRYPT_DIR (SELF directory decrypt removed)
  BREW_LAST_RET,
  BREW_UNUSED_TESTKIT_CHECK, // was BREW_TESTKIT_CHECK (local probe used instead)
  BREW_ENABLE_TOOLBOX,
  BREW_INJECT_PLUGIN,
  BREW_LOAD_SPRX,
  BREW_UNLOAD_ALL_SPRX,
  BREW_CHMOD_DIR,
  BREW_ADJUST_FAN_SPEED,

  BREW_UTIL_TEST_CONNECTION = 0x8000000u,
  BREW_UTIL_RETURN_VALUE = 0x8000002u,
  BREW_UTIL_DAEMON_PID,
  BREW_UTIL_TOGGLE_FTP,  // Stable ordinal retained from the former FTP toggle.
  BREW_UTIL_UNUSED_KLOG, // was BREW_UTIL_TOGGLE_KLOG (service removed)
  BREW_UTIL_UNUSED_DPI, // was TOGGLE_DPI (DirectPKGInstaller removed)
  BREW_UTIL_LAUNCH_PAYLOAD,
  BREW_UTIL_UNUSED_SHELLUI_ON_STANDBY, // was SHELLUI_ON_STANDBY; toolbox follows SceSysCore EXEC
  BREW_UTIL_GET_GAME_VER,
  BREW_UTIL_GET_GAME_CHEAT,
  BREW_UTIL_TOGGLE_CHEAT,
  BREW_UTIL_DOWNLOAD_CHEATS, // git catalog sync (was UNUSED after zip download removal)
  BREW_UTIL_UNUSED_RELOAD_CHEATS, // was RELOAD_CHEATS (index cache removed; file-sig hot-reload)
  BREW_UTIL_UNUSED_DOWNLOAD_KSTUFF, // was DOWNLOAD_KSTUFF (online kstuff download removed)
  BREW_UTIL_UNUSED_LEGACY_CMD_SERVER, // was TOGGLE_LEGACY_CMD_SERVER (TCP 9028 removed)
  BREW_UTIL_CHEAT_SYNC_STATUS, // last git cheat-sync snapshot
  BREW_UTIL_CANCEL_CHEAT_SYNC, // cooperatively stop the active catalog sync
  // Retain the two released ordinals; the former built-in service is gone.
  BREW_UTIL_UNUSED_LEGACY_SERVICE_SCAN,
  BREW_UTIL_UNUSED_LEGACY_SERVICE_TOGGLE,

  // New command uses an explicit value so adding it cannot shift the legacy
  // sequential command block above.
  BREW_UTIL_FTP_STATUS = 0x8000014u,
  BREW_UTIL_RECOVER_FTP = 0x8000015u,
  BREW_UTIL_TOGGLE_SHADOWMOUNT = 0x8000016u,
  BREW_UTIL_SHADOWMOUNT_STATUS = 0x8000017u,
  /** Scarica solo i trucchi di un gioco (titleId + versione), mai l'intera raccolta. */
  BREW_UTIL_DOWNLOAD_GAME_CHEATS = 0x8000018u,
  /** Elimina i file dei trucchi di un solo gioco (titleId + versione). */
  BREW_UTIL_DELETE_GAME_CHEATS = 0x8000019u,
  /** Elenca i salvataggi presenti (savedata.db di ogni utente locale). */
  BREW_UTIL_LIST_SAVES = 0x800001Au,
  /** Elenca gli slot USB montati utilizzabili per l'esportazione. */
  BREW_UTIL_LIST_SAVE_USB = 0x800001Bu,
  /** Esporta un salvataggio (immagine cifrata cosi' com'e') su USB, zippato. */
  BREW_UTIL_EXPORT_SAVE = 0x800001Cu,
  /** Importa un salvataggio da USB (zip creato da BREW_UTIL_EXPORT_SAVE),
   *  ri-intestandolo all'account/utente di destinazione se necessario. */
  BREW_UTIL_IMPORT_SAVE = 0x800001Du,
  /** Elenca gli zip di salvataggi importabili trovati sulle USB montate. */
  BREW_UTIL_LIST_SAVE_IMPORTS = 0x800001Eu,
  /** Elenca i profili locali (savedata.db) disponibili come destinazione import. */
  BREW_UTIL_LIST_LOCAL_UIDS = 0x800001Fu,

  // Legacy: manual elfldr launch removed (embedded 9020 is bootstrapper-managed)
  BREW_UTIL_LAUNCH_ELFLDR = 0xE1F1D8u,
  BREW_RELOAD_SETTINGS = 0xC0FFEEu,

  // BREW_TOGGLE_PS5DEBUG removed (ps5debug no longer embedded)

  //KILL MAIN DAEMOM
  BREW_KILL_DAEMON = 0xDEAD0001u,
  /** Crit: stop owned util/loader → restart SceShellUI → exit daemon. */
  BREW_SHUTDOWN_STACK = 0xDEAD0002u,
  BREW_FORCE_KILL_PID = 0xDEADCAFEu,
};

/** TCP control port on crit daemon (LAN). Same wire as scripts/shutdown_litehen.py. */
#define LITEHEN_CTRL_TCP_PORT 9048
/** TCP control frame magic: ASCII 'LITE' as BE u32. */
#define LITEHEN_CTRL_TCP_MAGIC 0x4C495445u
/** TCP cmd: full stack shutdown (util + ShellUI + daemon). */
#define LITEHEN_CTRL_TCP_CMD_SHUTDOWN 1u

struct IPCMessage {
  int magic = 0xDEADBABE;
  enum DaemonCommands cmd;
  int error = 0;
  char msg[DAEMON_BUFF_MAX];
};
