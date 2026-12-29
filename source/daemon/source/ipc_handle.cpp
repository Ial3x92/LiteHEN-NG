/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 * Crit daemon IPC command dispatch.
 * Transport (listen/accept/thread) stays in msg.cpp.
 */
#include "daemon_ops.hpp"
#include <cstdlib>
#include "ipc.hpp"
#include <litehen/platform.h>
#include <litehen/plugin_key.hpp>
#include <litehen/system_tmp.h>
#include <litehen/settings.hpp>
#include <litehen/sprx_loader.hpp>
#include <litehen/sprx_plugin_manager.hpp>
#include <litehen/proc_query.h>
#include "litehen_cjson.hpp"
#include "globalconf.hpp"
#include <msg.hpp>
#include <atomic>
#include <string>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <cstring>
#include <fcntl.h>
#include <signal.h>
#include <strings.h>

/* .plugin (etaHEN format): 29-byte header "etaHEN_PLUGIN" + titleID + version,
 * then the ELF. The ELF runs as its own process, like etaHEN does. */
#include <elfldr_remote.h>
#include <vector>
#include <cstdio>
#include <cstdlib>

namespace {
/* SprxPluginManager::unload_all_for_pid() never consults the target
 * provider (it works off an explicit pid, not "the current game"), but the
 * constructor still asks for one. This exists only to satisfy that. */
class NullSprxTargetProvider final : public litehen::sprx::ISprxTargetProvider {
public:
  bool current(litehen::sprx::SprxTarget *) noexcept override { return false; }
};
} // namespace

static bool litehen_launch_etahen_plugin(const std::string &path) {
  constexpr size_t kHeader = 29;
  constexpr size_t kMaxSize = 32u * 1024u * 1024u;
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0)
    return false;
  struct stat st {};
  if (fstat(fd, &st) != 0 || st.st_size <= (off_t)kHeader ||
      (size_t)st.st_size > kMaxSize) {
    close(fd);
    return false;
  }
  std::vector<uint8_t> buf((size_t)st.st_size);
  const bool read_ok =
      read(fd, buf.data(), buf.size()) == (ssize_t)buf.size();
  close(fd);
  if (!read_ok || memcmp(buf.data(), "etaHEN_PLUGIN", 13) != 0)
    return false;
  const uint8_t *elf = buf.data() + kHeader;
  const size_t elf_size = buf.size() - kHeader;
  if (elf_size < 4 || memcmp(elf, "\x7f" "ELF", 4) != 0)
    return false;

  char tid[11] = {0};
  memcpy(tid, buf.data() + 14, 10);
  /* Same checks as etaHEN's is_valid_plugin: titleID = 4 uppercase letters,
   * 5 digits, NUL; version: only the first 3 characters are checked, each a
   * digit or '.'. */
  bool tid_ok = true;
  for (int i = 0; i < 4; i++)
    tid_ok = tid_ok && tid[i] >= 'A' && tid[i] <= 'Z';
  for (int i = 4; i < 9; i++)
    tid_ok = tid_ok && tid[i] >= '0' && tid[i] <= '9';
  tid_ok = tid_ok && tid[9] == '\0';
  bool ver_ok = true;
  for (int i = 0; i < 3; i++) {
    const char c = (char)buf[14 + 10 + i];
    ver_ok = ver_ok && (c == '.' || (c >= '0' && c <= '9'));
  }
  if (!tid_ok || !ver_ok) {
    char head[30] = {0};
    for (int i = 0; i < 29; i++) {
      const uint8_t b = buf[i];
      head[i] = (b >= 32 && b < 127) ? (char)b : '?';
    }
    LOG_INFO("plugin: invalid header tid_ok=%d ver_ok=%d first29=[%s]",
             (int)tid_ok, (int)ver_ok, head);
    return false;
  }
  const std::string id(tid);

  const std::string dir = "/data/LiteHEN/plugin_run";
  mkdir(dir.c_str(), 0777);
  const std::string pidfile = dir + "/" + id + ".pid";

  /* Stop the copy started before, if it is still alive. */
  if (int old = open(pidfile.c_str(), O_RDONLY); old >= 0) {
    char t[32] = {0};
    const ssize_t r = read(old, t, sizeof(t) - 1);
    close(old);
    /* Only kill it if the PID is still alive (stale PID files are skipped). */
    if (r > 0 && atoi(t) > 1 && kill((pid_t)atoi(t), 0) == 0)
      kill((pid_t)atoi(t), SIGKILL);
    unlink(pidfile.c_str());
  }

  /* Fake app like etaHEN: /system_ex/app/<TID> with sce_sys/param.json, and
   * eboot.bin copied from the NPXS40028 template when the console has it. */
  const std::string app = "/system_ex/app/" + id;
  mkdir("/system_ex/app", 0777);
  mkdir(app.c_str(), 0777);
  mkdir((app + "/sce_sys").c_str(), 0777);
  {
    const std::string tmpl = "/system_ex/app/NPXS40028/eboot.bin";
    if (int src = open(tmpl.c_str(), O_RDONLY); src >= 0) {
      struct stat est {};
      if (fstat(src, &est) == 0 && est.st_size > 0) {
        std::vector<uint8_t> eb((size_t)est.st_size);
        if (read(src, eb.data(), eb.size()) == (ssize_t)eb.size()) {
          if (int dst = open((app + "/eboot.bin").c_str(),
                             O_WRONLY | O_CREAT | O_TRUNC, 0777);
              dst >= 0) {
            write(dst, eb.data(), eb.size());
            close(dst);
          }
        }
      }
      close(src);
    } else {
      LOG_INFO("plugin app: template %s not found, eboot.bin not copied",
               tmpl.c_str());
    }
  }
  {
    const std::string json =
        "{\n    \"applicationCategoryType\": 33554432,\n"
        "    \"localizedParameters\": {\n"
        "        \"defaultLanguage\": \"en-US\",\n"
        "        \"en-US\": {\n"
        "            \"titleName\": \"LiteHEN Plugin\"\n"
        "        }\n"
        "    },\n"
        "    \"titleId\": \"" + id + "\"\n}\n";
    if (int pj = open((app + "/sce_sys/param.json").c_str(),
                      O_WRONLY | O_CREAT | O_TRUNC, 0666);
        pj >= 0) {
      write(pj, json.data(), json.size());
      close(pj);
    }
  }

  const std::string stage = dir + "/" + id + ".elf";
  const pid_t pid =
      elfldr_remote_litehen_write_and_launch_get_pid(stage.c_str(), elf,
                                                    elf_size);
  if (pid <= 1)
    return false;
  if (int pf = open(pidfile.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
      pf >= 0) {
    char t[32];
    const int l = snprintf(t, sizeof(t), "%d", (int)pid);
    write(pf, t, (size_t)l);
    close(pf);
  }
  /* Same state file the payloads use: ShellUI shows the toggle from it, and
   * /system_tmp is cleared at boot. */
  {
    char tmp_pid[256];
    mkdir(LITEHEN_SYSTEM_TMP_ROOT, 0777);
    mkdir(LITEHEN_SYSTEM_TMP_PID_ROOT, 0777);
    litehen_system_tmp_pid_path(tmp_pid, sizeof(tmp_pid),
                                litehen_plugin_key(path).c_str());
    if (int pf = open(tmp_pid, O_WRONLY | O_CREAT | O_TRUNC, 0666); pf >= 0) {
      char t[32];
      const int l = snprintf(t, sizeof(t), "%d", (int)pid);
      write(pf, t, (size_t)l);
      close(pf);
    }
  }
  return true;
}
/* Stops the process started from a .plugin: the title ID comes from the same
 * header, the PID from the pid file written at launch. Returns true when no
 * live process is left. */
static bool litehen_stop_etahen_plugin(const std::string &path) {
  uint8_t head[29] = {0};
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0)
    return false;
  const ssize_t n = read(fd, head, sizeof(head));
  close(fd);
  if (n != (ssize_t)sizeof(head) || memcmp(head, "etaHEN_PLUGIN", 13) != 0)
    return false;
  char tid[11] = {0};
  memcpy(tid, head + 14, 10);
  /* titleID = 9 characters (4 letters + 5 digits) followed by NUL, the same
   * layout the launch path checks. */
  for (int i = 0; i < 4; i++)
    if (tid[i] < 'A' || tid[i] > 'Z')
      return false;
  for (int i = 4; i < 9; i++)
    if (tid[i] < '0' || tid[i] > '9')
      return false;
  if (tid[9] != '\0')
    return false;
  const std::string pidfile =
      std::string("/data/LiteHEN/plugin_run/") + tid + ".pid";
  {
    char tmp_pid[256];
    litehen_system_tmp_pid_path(tmp_pid, sizeof(tmp_pid),
                                litehen_plugin_key(path).c_str());
    unlink(tmp_pid);
  }
  int pf = open(pidfile.c_str(), O_RDONLY);
  if (pf < 0)
    return true; /* nothing was started */
  char t[32] = {0};
  const ssize_t r = read(pf, t, sizeof(t) - 1);
  close(pf);
  const int pid = r > 0 ? atoi(t) : 0;
  if (pid > 1 && kill((pid_t)pid, 0) == 0)
    kill((pid_t)pid, SIGKILL);
  unlink(pidfile.c_str());
  return true;
}



bool copyRecursive(const char *source, const char *destination);
bool copyFile(const char *source, const char *destination);
void calculateSize(uint64_t size, char *result);
uint64_t calculateTotalSize(const char *path);
extern "C" int unmount(const char *path, int flags);

void handleIPC(clientArgs *client, std::string &inputStr,
               DaemonCommands command) {

  int sender_app = client->socket;

  struct stat buffer;
  std::string path_buf, path_buf2, json_path;
  const char *path = nullptr, *dest = nullptr;
  char size_buf[0x255];

  std::string out_var = "Nothing"; // default send var

  LOG_DEBUG("Received IPC command 0x%X", command);

  litehen_cjson::Root my_json(inputStr);
  if (!my_json) {
    LOG_ERROR("Error parsing JSON");
    litehen_notify(true, "notify.ipc.json_parse");
    reply(sender_app, true);
    return;
  }

  switch (command) {
  case BREW_TEST_CONNECTION: {
    reply(sender_app, false, out_var);
    break;
  }
  case BREW_ENABLE_TOOLBOX: {
    LOG_DEBUG("rest: IPC BREW_ENABLE_TOOLBOX");
    if(cmd_enable_toolbox()){
        LOG_DEBUG("rest: BREW_ENABLE_TOOLBOX ok");
        reply(sender_app, false);
    } else {
        LOG_DEBUG("rest: BREW_ENABLE_TOOLBOX failed");
        reply(sender_app, true);
    }
    break;
  }
  case BREW_INJECT_PLUGIN: {
    /* Only etaHEN-format .plugin files inside a LiteHEN plugins folder.
     * "stop":1 ends the process started earlier from the same file. */
    std::string plugin_path =
        std::string(litehen_cjson::string_item(my_json.get(), "path", ""));
    const bool stop = litehen_cjson::int_item(my_json.get(), "stop") != 0;
    /* The daemon sees /data; /user/data is the ShellUI view. */
    if (plugin_path.rfind("/user/data/", 0) == 0)
      plugin_path.erase(0, 5);
    const bool is_plugin_file =
        plugin_path.size() > 7 &&
        plugin_path.compare(plugin_path.size() - 7, 7, ".plugin") == 0;
    const bool path_ok = plugin_path.rfind("/data/LiteHEN/plugins/", 0) == 0 &&
                         is_plugin_file &&
                         plugin_path.find("..") == std::string::npos;
    bool ok = false;
    if (path_ok)
      ok = stop ? litehen_stop_etahen_plugin(plugin_path)
                : litehen_launch_etahen_plugin(plugin_path);
    LOG_INFO("plugin %s: path=%s path_ok=%d ok=%d", stop ? "stop" : "inject",
             plugin_path.c_str(), (int)path_ok, (int)ok);
    /* Only a failed start is reported; stopping never shows the error. */
    if (!ok && !stop)
      litehen_notify(true, "notify.toolbox.inject_failed");
    reply(sender_app, !ok);
    break;
  }
  case BREW_LOAD_SPRX: {
    /* Load or unload an SPRX/PRX module in the running BigApp via ptrace.
     * The ShellUI sends {"path":"/data/LiteHEN/sprx/module.sprx","unload":0}. */
    std::string sprx_path =
        std::string(litehen_cjson::string_item(my_json.get(), "path", ""));
    const bool do_unload = litehen_cjson::int_item(my_json.get(), "unload") != 0;
    /* Normalize /user/data → /data for the daemon context. */
    if (sprx_path.rfind("/user/data/", 0) == 0)
      sprx_path.erase(0, 5);
    /* Validate path: must be under a LiteHEN sprx folder, must end in
     * .prx or .sprx, no path traversal. */
    const bool ext_ok = [&] {
      const size_t dot = sprx_path.find_last_of('.');
      if (dot == std::string::npos)
        return false;
      const std::string ext = sprx_path.substr(dot);
      return ext == ".prx" || ext == ".sprx" || ext == ".PRX" || ext == ".SPRX";
    }();
    const bool path_ok =
        (sprx_path.rfind("/data/LiteHEN/sprx/", 0) == 0 ||
         sprx_path.rfind("/usb0/LiteHEN/sprx/", 0) == 0 ||
         sprx_path.rfind("/usb1/LiteHEN/sprx/", 0) == 0) &&
        ext_ok && sprx_path.find("..") == std::string::npos;
    if (!path_ok) {
      LOG_ERROR("SPRX bad path: %s", sprx_path.c_str());
      litehen_notify(true, "notify.sprx.bad_path");
      reply(sender_app, true);
      break;
    }
    /* Find the running BigApp process. */
    const pid_t game_pid =
        litehen_find_pid_ex(/*name=*/"", /*needle=*/false,
                            /*for_bigapp=*/true, /*exact=*/false);
    if (game_pid <= 0) {
      LOG_ERROR("SPRX: no running game found");
      litehen_notify(true, "notify.sprx.no_game");
      reply(sender_app, true);
      break;
    }
    /* Extract basename for module lookup. */
    const size_t last_slash = sprx_path.find_last_of('/');
    const std::string module_name =
        last_slash != std::string::npos ? sprx_path.substr(last_slash + 1)
                                        : sprx_path;
    /* Get the running game's title ID for the allowlist. */
    std::string running_tid;
    int bigapp_id = -1;
    Get_Running_App_TID(running_tid, bigapp_id);

    litehen::sprx::NoopTargetAccessPolicy noop_policy;
    litehen::sprx::PtraceSprxRuntime runtime;
    /* Allow any title — the path whitelist is the safety gate. */
    litehen::sprx::TitleIdAllowlist allowlist;
    if (!running_tid.empty())
      allowlist.add_exact(running_tid);
    litehen::sprx::SprxLoader loader(runtime, noop_policy, allowlist);

    bool ok = false;
    if (do_unload) {
      litehen::sprx::UnloadRequest req;
      req.pid = game_pid;
      req.module_name = module_name;
      const auto result = loader.unload(req);
      ok = result.succeeded();
      LOG_INFO("SPRX unload: path=%s pid=%d status=%s ok=%d",
               sprx_path.c_str(), (int)game_pid,
               litehen::sprx::unload_status_name(result.status), (int)ok);
      if (!ok)
        litehen_notify(true, "notify.sprx.unload_failed");
      else
        litehen_notify(false, "notify.sprx.unloaded");
    } else {
      litehen::sprx::LoadRequest req;
      req.pid = game_pid;
      req.path = sprx_path;
      if (!running_tid.empty())
        req.title_id = running_tid;
      const auto result = loader.load(req);
      ok = result.succeeded();
      LOG_INFO("SPRX load: path=%s pid=%d status=%s ok=%d",
               sprx_path.c_str(), (int)game_pid,
               litehen::sprx::load_status_name(result.status), (int)ok);
      if (!ok)
        litehen_notify(true, "notify.sprx.load_failed");
      else
        litehen_notify(false, "notify.sprx.loaded");
    }
    reply(sender_app, !ok);
    break;
  }
  case BREW_UNLOAD_ALL_SPRX: {
    /* Unload every SPRX/PRX currently loaded in the running BigApp.
     * Called from KillAppWithReason_Hook before the game process exits,
     * so that hook-bearing modules are cleanly stopped. */
    const pid_t game_pid =
        litehen_find_pid_ex(/*name=*/"", /*needle=*/false,
                            /*for_bigapp=*/true, /*exact=*/false);
    if (game_pid <= 0) {
      LOG_INFO("UNLOAD_ALL_SPRX: no running game");
      reply(sender_app, false);
      break;
    }

    litehen::sprx::NoopTargetAccessPolicy noop_policy;
    litehen::sprx::PtraceSprxRuntime runtime;
    NullSprxTargetProvider null_target_provider;
    litehen::sprx::SprxPluginManager manager(runtime, noop_policy,
                                             null_target_provider);
    manager.set_scan_directory("/data/LiteHEN/sprx");
    const auto result = manager.unload_all_for_pid(game_pid);
    LOG_INFO("UNLOAD_ALL_SPRX: unloaded %d/%d modules from pid=%d",
             result.unloaded, result.attempted, (int)game_pid);
    reply(sender_app, false);
    break;
  }
  case BREW_LAST_RET: {
    /* Tracks last reply() error for this process (not this call's local). */
    const int last = daemon_last_ipc_error();
    reply(sender_app, last != 0, last != 0 ? "1" : "0");
    break;
  }
  case BREW_UNUSED_ACTIVATE_DUMPER:
    LOG_WARN("BREW_ACTIVATE_DUMPER: unsupported (legacy dumper removed)");
    reply(sender_app, true);
    break;
  case BREW_UNUSED_DECRYPT_DIR:
    /* SELF directory decrypt removed from LiteHEN. */
    LOG_WARN("BREW_DECRYPT_DIR: unsupported (removed)");
    reply(sender_app, true);
    break;
  case BREW_UNUSED_TESTKIT_CHECK:
    /* Prefer local probe in clients; keep ordinal for IPC compatibility. */
    LOG_WARN("BREW_TESTKIT_CHECK: unsupported (removed)");
    reply(sender_app, true);
    break;
  case BREW_REMOUNT_FOLDER:
    path_buf = std::string(litehen_cjson::string_item(my_json.get(), "mount_dest", ""));
    path_buf2 = std::string(litehen_cjson::string_item(my_json.get(), "mount_src", ""));
    json_path = path_buf + "/sce_sys/param.json";
    LOG_DEBUG("remount source selected: %s", path_buf2.c_str());

    if(path_buf.rfind("/user") == std::string::npos && path_buf.length() <= strlen("/system_ex/app/")) {
      litehen_notify(true, "notify.ipc.invalid_path", path_buf.length());
      reply(sender_app, true);
      break;
    }

    mkdir(path_buf.c_str(), 0777);

    if (if_exists(json_path.c_str())) {
      LOG_DEBUG("param.json exists, trying to unmount");
      int retries = 0;
      do {
        if (retries == 0)
          LOG_DEBUG("unmounting before remount");
        else
          LOG_ERROR("retrying attempt unmounting %d | prev. error %s", retries, strerror(errno));

        if (retries >= 20) {
          litehen_notify(true, "notify.fs.unmount",
                 strerror(errno));
          reply(sender_app, true);
          break;
        }
        retries++;

      } while (unmount(path_buf.c_str(), MNT_FORCE) < 0);
    }

    if (!remount(path_buf2.c_str(), path_buf.c_str(), MNT_FORCE)) {
      if (errno == EBADF || errno == EPERM ||
          errno == EIO) { // if anyone repots a game not mounting til the 2nd
                          // time look at this
        LOG_DEBUG("remount failed, trying to unmount first");
        unmount(path_buf.c_str(), MNT_FORCE);
      }
      if (!remount(path_buf2.c_str(), path_buf.c_str(), MNT_UPDATE)) {
        litehen_notify(true, "notify.fs.remount", strerror(errno),
               path_buf2.c_str());
        LOG_ERROR("remount error: %s Path: %s", strerror(errno),
                   path_buf2.c_str());
        reply(sender_app, true);
        break;
      } 
    }

    reply(sender_app, false);
    break;
  case BREW_STAT_CMD: {
    path = litehen_cjson::string_item(my_json.get(), "path");
    if (!path || !*path) {
      LOG_ERROR("BREW_STAT_CMD: missing path");
      reply(sender_app, true);
      break;
    }
    if (stat(path, &buffer) == 0) {
      snprintf(size_buf, sizeof(size_buf), "%ld", buffer.st_size);
      LOG_DEBUG("%s exists | size %s", path, size_buf);
      reply(sender_app, false, size_buf);
    } else {
      LOG_ERROR("error for %s | %s", path, strerror(errno));
      reply(sender_app, true);
    }
    break;
  }
  case BREW_CALC_DIR_SIZE: {
    path = litehen_cjson::string_item(my_json.get(), "path");
    if (!path || !*path) {
      LOG_ERROR("BREW_CALC_DIR_SIZE: missing path");
      reply(sender_app, true);
      break;
    }
    uint64_t size = calculateTotalSize(path);
    snprintf(size_buf, sizeof(size_buf), "%lu",
             static_cast<unsigned long>(size));
    LOG_DEBUG("calculated directory size %s", size_buf);
    reply(sender_app, false, size_buf);
    break;
  }
  case BREW_COPY_FILE: {
    path = litehen_cjson::string_item(my_json.get(), "path");
    dest = litehen_cjson::string_item(my_json.get(), "dest");
    if (!path || !*path || !dest || !*dest) {
      LOG_ERROR("BREW_COPY_FILE: missing path/dest");
      reply(sender_app, true);
      break;
    }
    if (copyFile(path, dest)) {
      reply(sender_app, false);
    } else {
      LOG_ERROR("error for %s | %s", path, strerror(errno));
      reply(sender_app, true);
    }
    break;
  }
  case BREW_COPY_DIR: {
    path = litehen_cjson::string_item(my_json.get(), "path");
    dest = litehen_cjson::string_item(my_json.get(), "dest");
    if (!path || !*path || !dest || !*dest) {
      LOG_ERROR("BREW_COPY_DIR: missing path/dest");
      reply(sender_app, true);
      break;
    }
    snprintf(size_buf, sizeof(size_buf), "%lu",
             static_cast<unsigned long>(calculateTotalSize(path)));
    if (copyRecursive(path, dest)) {
      reply(sender_app, false, size_buf);
    } else {
      LOG_ERROR("error for %s | %s", path, strerror(errno));
      reply(sender_app, true);
    }
    break;
  }
  case BREW_DELETE_DIR: {
    path = litehen_cjson::string_item(my_json.get(), "path");
    if (!path || !*path) {
      LOG_ERROR("BREW_DELETE_DIR: missing path");
      reply(sender_app, true);
      break;
    }
    if (rmtree(path)) {
      reply(sender_app, false);
    } else {
      reply(sender_app, true);
    }
    break;
  }
  case BREW_TEST_SB_FILE: {
    path = litehen_cjson::string_item(my_json.get(), "path");
    if (!path || !*path) {
      LOG_ERROR("BREW_TEST_SB_FILE: missing path");
      reply(sender_app, true);
      break;
    }
    reply(sender_app, !test_sb_file(path));
    break;
  }
  case BREW_DAEMON_PID: {
    snprintf(size_buf, sizeof(size_buf), "%d", getpid());
    reply(sender_app, false, size_buf);
    break;
  }
  case BREW_UNUSED_1: {
    // This command is not used anymore but kept for backwards compatibility
    litehen_notify(true, "notify.ipc.unused");
    reply(sender_app, true);
    break;
  }
  case BREW_ADJUST_FAN_SPEED: {
    int speed = litehen_cjson::int_item(my_json.get(), "speed");
    int enabled = litehen_cjson::int_item(my_json.get(), "enabled");
    LOG_DEBUG("Adjusting Fan Speed to: %d", speed);
    if (speed < litehen::kFanThresholdMinCelsius ||
        speed > litehen::kFanThresholdMaxCelsius) {
      litehen_notify(true, "notify.fan.invalid_speed", speed);
      reply(sender_app, true);
      break;
    }

    if (!enabled) {
      litehen_notify(true, "notify.fan.disabled");
      restore_automatic_fan();
      const litehen::Settings saved = g_settings.update([](litehen::Settings &s) {
        s.enable_fan_speed = false;
      });
      if (litehen::settings_save(saved)) {
        SettingsNoteDiskWritten();
      } else {
        LOG_ERROR("Fan disable: failed to persist settings");
      }
      reply(sender_app, false);
      break;
    }

    if (set_fan_threshold(speed)) {
      litehen_notify(true, "notify.fan.adjusted", speed);
      const litehen::Settings saved = g_settings.update([speed](litehen::Settings &s) {
        s.enable_fan_speed = true;
        s.fan_threshold = speed;
      });
      if (litehen::settings_save(saved)) {
        SettingsNoteDiskWritten();
      } else {
        LOG_ERROR("Fan enable: memory updated but disk twin save failed");
      }
      reply(sender_app, false);
    } else {
      litehen_notify(true, "notify.fan.adjust_failed");
      reply(sender_app, true);
    }
    break;
  }
  case BREW_KILL_DAEMON: {
    /* Soft self-exit only (legacy). Prefer BREW_SHUTDOWN_STACK for full teardown. */
    is_handler_enabled = false;
    reply(sender_app, false);
    usleep(50 * 1000);
    exit(1337);
    break;
  }
  case BREW_SHUTDOWN_STACK: {
    /* Reply first so Unix/TCP clients get a frame before we tear down. */
    LOG_INFO("BREW_SHUTDOWN_STACK from client");
    reply(sender_app, false, "shutting down");
    usleep(100 * 1000);
    cmd_shutdown_litehen_stack();
    break;
  }
  case BREW_FORCE_KILL_PID: {
    int pid = litehen_cjson::int_item(my_json.get(), "pid");
    /* <=1: invalid / system; never TerminateProcess(1) (hangs ShellUI IPC). */
    if (pid <= 1) {
      LOG_ERROR("Invalid/system PID for FORCE_KILL: %d", pid);
      reply(sender_app, true);
      break;
    }

    ForceKillProc(pid);
    reply(sender_app, false);
    break;
  }
  case BREW_RELOAD_SETTINGS: {
    LoadSettings(/*force=*/true);
    litehen_notify(true, "notify.settings.reloaded");
    reply(sender_app, false);
    break;
  }
  case BREW_CHMOD_DIR: {
	LOG_DEBUG("BREW_CHMOD_DIR called");
    path = litehen_cjson::string_item(my_json.get(), "path");
    if(!path) {
      LOG_ERROR("Invalid path for chmod");
      reply(sender_app, true);
      break;
	}
   // kernel_set_ucred_authid(getpid(), 0x4801000000000013L);
	  change_permissions_recursive(path);
	  reply(sender_app, false);
    break;
  }
  default:
    litehen_notify(true, "notify.ipc.unknown_command", command);
    reply(sender_app, true);
    break;
  }
}
