/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * PKG path validation and AppInstUtil submission.
 * Adapted from OnionHEN (GPL-3.0-or-later), the project LiteHEN derives from.
 *
 * The ABI (MetaInfo tail / PlayGoInfo size), the already-loaded-module
 * lookup and the shellui-path-first retry order below come from
 * seregonwar/PkgPathFinder's static analysis of FW 13.60 (our own stated
 * max-supported firmware) — the first two were silent ABI mismatches that
 * would misdirect or corrupt the call regardless of path or privilege.
 */
#include "pkg_installer.hpp"
#include <string>

#include <cctype>
#include <cerrno>
#include <cstdint>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>

#include <litehen/log.h>
#include <ps5/kernel.h>

namespace {

/* "Not needed" is the measured, not just the assumed, state here. We
 * originally swapped to a system-level ucred authid around every
 * initialize()/install_by_package() call "to be safe" even though
 * PkgPathFinder's FW 13.60 analysis already showed the native in-process
 * installer (ShellUI's own Package Installer, calling from the exact same
 * process context we do) performs no such swap. On hardware that swap was
 * the actual remaining stall on press -- each kernel_get_ucred_authid /
 * kernel_set_ucred_authid round trip is a real kernel R/W primitive, not a
 * cheap syscall, and the four of them (acquire+release around initialize,
 * acquire+release around install_by_package) ran even on the background
 * thread, where they still visibly stutter the whole system for their
 * duration -- backgrounding only moves work off the UI thread, it doesn't
 * make kernel R/W free. Dropped entirely; if some future firmware/content
 * combination turns out to need it after all, PkgPathFinder's analysis is
 * the reference to revisit, not a blanket swap "to be safe". */

constexpr std::size_t kNumLanguages = 30;
constexpr std::size_t kNumPlayGoIds = 64;
constexpr std::size_t kContentIdSize = 0x30;
constexpr std::size_t kLanguageSize = 8;
constexpr std::size_t kScenarioIdSize = 3;

/* Sony's installer service reads the eight qwords following icon_url on
 * FW 13.60 (a non-zero value there diverts it onto its patch-install path
 * instead of a fresh install); our old 6-pointer struct left that stack
 * memory uninitialized. Zero-initializing MetaInfo{} now covers it. */
struct MetaInfo {
  const char *uri;
  const char *ex_uri;
  const char *playgo_scenario_id;
  const char *content_id;
  const char *content_name;
  const char *icon_url;
  std::uint64_t tail[8];
};

struct AppInstallPkgInfo {
  char content_id[kContentIdSize];
  int content_type;
  int content_platform;
};

struct AppInstallErrorInfo {
  std::int32_t error_code;
  std::int32_t version;
  char description[512];
  char type[9];
};

/* Layout from nexHEN's own (hardware-exercised) AppInstUtil wrapper, not
 * independently re-verified by us the way PlayGoInfo's size was -- the
 * fields this file actually reads (status, downloaded_size, total_size,
 * error_info) are at the front and stable even if something past them
 * turns out to differ. */
struct AppInstallStatusInstalled {
  char status[16];
  char src_type[8];
  std::uint32_t remain_time;
  std::uint64_t downloaded_size;
  std::uint64_t initial_chunk_size;
  std::uint64_t total_size;
  std::uint32_t promote_progress;
  AppInstallErrorInfo error_info;
  std::int32_t local_copy_percent;
  bool is_copy_only;
};

struct PlayGoInfo {
  char languages[kNumLanguages][kLanguageSize];
  char playgo_scenario_ids[kNumPlayGoIds][kScenarioIdSize];
  char content_ids[kNumPlayGoIds][kContentIdSize];
  /* Verified PS5 AppInstUtil ABI: 0x2708 bytes total (libSceAppInstUtil
   * forwards exactly this many bytes over IPC); our old 6480 was 8 short. */
  unsigned char unknown[6488];
};
static_assert(sizeof(PlayGoInfo) == 0x2708, "PlayGoInfo ABI size mismatch");

using InitializeFn = int (*)();
using InstallByPackageFn = int (*)(MetaInfo *, AppInstallPkgInfo *, PlayGoInfo *);
using GetInstallStatusFn = int (*)(const char *, AppInstallStatusInstalled *);

struct AppInstApi {
  int module_id = -1;
  /* True: module_id is a kernel-side dynlib id (from kernel_dynlib_handle),
   * resolved with kernel_dynlib_dlsym. False: a sceKernelLoadStartModule
   * userspace module handle, a different id space, resolved with the plain
   * sceKernelDlsym syscall instead. Only meaningful once module_id >= 0. */
  bool module_from_kernel_handle = false;
  InitializeFn initialize = nullptr;
  InstallByPackageFn install_by_package = nullptr;
  GetInstallStatusFn get_install_status = nullptr;
  /* Module found and both symbols resolved -- safe to cache forever, these
   * addresses don't change for the life of the process. Deliberately NOT
   * "AppInstUtil is initialized": see resolve_appinst_api(). */
  bool symbols_resolved = false;
  /* True only once initialize() has itself returned 0. See
   * resolve_appinst_api() for why this -- and not "ever attempted" -- is
   * what gates re-running it. */
  bool initialize_succeeded = false;
};

AppInstApi g_appinst;

extern "C" int sceKernelLoadStartModule(const char *name, std::size_t argc,
                                        const void *argv, std::uint32_t flags,
                                        std::uint32_t opt, int *result);
extern "C" int sceKernelDlsym(int handle, const char *symbol, void **addrp);

int resolve_appinst_api(std::string &stage) {
  if (!g_appinst.symbols_resolved) {
    if (g_appinst.module_id < 0) {
      /* libSceAppInstUtil.sprx is already loaded in SceShellUI (the native
       * Package Installer links it); sceKernelLoadStartModule on an
       * already-loaded module fails with ENOENT under the vsh sandbox, which
       * reproduces our exact symptom. Prefer the loaded handle. */
      std::uint32_t handle = 0;
      if (kernel_dynlib_handle(getpid(), "libSceAppInstUtil.sprx", &handle) == 0 &&
          handle != 0) {
        g_appinst.module_id = static_cast<int>(handle);
        g_appinst.module_from_kernel_handle = true;
      } else {
        g_appinst.module_id = sceKernelLoadStartModule(
            "/system/common/lib/libSceAppInstUtil.sprx", 0, nullptr, 0, 0,
            nullptr);
        if (g_appinst.module_id < 0)
          g_appinst.module_id = sceKernelLoadStartModule(
              "/system_ex/common/lib/libSceAppInstUtil.sprx", 0, nullptr, 0, 0,
              nullptr);
        if (g_appinst.module_id < 0) {
          stage = "module";
          return g_appinst.module_id;
        }
        g_appinst.module_from_kernel_handle = false;
      }
    }

    /* kernel_dynlib_handle() hands back a kernel-side dynlib id, not a
     * sceKernelLoadStartModule-style userspace module handle -- the two id
     * spaces need their matching dlsym primitive (kernel_dynlib_dlsym vs.
     * the plain sceKernelDlsym syscall respectively). Using the wrong one
     * for whichever id this run actually holds failed with ESRCH
     * (0x80020003) every time, independent of which module-lookup path
     * above was taken. */
    unsigned long initialize_addr = 0;
    unsigned long install_addr = 0;
    unsigned long status_addr = 0;
    if (g_appinst.module_from_kernel_handle) {
      const std::uint32_t handle = static_cast<std::uint32_t>(g_appinst.module_id);
      initialize_addr =
          kernel_dynlib_dlsym(getpid(), handle, "sceAppInstUtilInitialize");
      install_addr = kernel_dynlib_dlsym(getpid(), handle,
                                         "sceAppInstUtilInstallByPackage");
      status_addr = kernel_dynlib_dlsym(getpid(), handle,
                                        "sceAppInstUtilGetInstallStatus");
    } else {
      void *initialize_ptr = nullptr;
      void *install_ptr = nullptr;
      void *status_ptr = nullptr;
      if (sceKernelDlsym(g_appinst.module_id, "sceAppInstUtilInitialize",
                        &initialize_ptr) == 0)
        initialize_addr = reinterpret_cast<unsigned long>(initialize_ptr);
      if (sceKernelDlsym(g_appinst.module_id, "sceAppInstUtilInstallByPackage",
                        &install_ptr) == 0)
        install_addr = reinterpret_cast<unsigned long>(install_ptr);
      if (sceKernelDlsym(g_appinst.module_id, "sceAppInstUtilGetInstallStatus",
                        &status_ptr) == 0)
        status_addr = reinterpret_cast<unsigned long>(status_ptr);
    }
    if (initialize_addr == 0) {
      stage = "dlsym_init";
      return -ENOENT;
    }
    if (install_addr == 0) {
      stage = "dlsym_install";
      return -ENOENT;
    }
    /* Not fatal on its own: a missing GetInstallStatus just means the queue
     * (pkg_queue.cpp) can't confirm real completion and has to trust the
     * initial install_by_package() success -- still better than refusing to
     * install at all. */
    if (status_addr == 0)
      LOG_WARN("pkg_installer: sceAppInstUtilGetInstallStatus missing, "
               "queue progress/completion can't be confirmed");

    g_appinst.initialize = reinterpret_cast<InitializeFn>(initialize_addr);
    g_appinst.install_by_package =
        reinterpret_cast<InstallByPackageFn>(install_addr);
    g_appinst.get_install_status =
        status_addr ? reinterpret_cast<GetInstallStatusFn>(status_addr) : nullptr;
    g_appinst.symbols_resolved = true;
  }

  /* Run initialize() until it has itself returned 0 once, then never again.
   *
   * Earlier this called initialize() on every single attempt, successes
   * included, deliberately not latching on its return code: a non-zero
   * return can mean either "really failed" or "ShellUI (or an earlier
   * attempt) already initialized AppInstUtil", the two aren't
   * distinguishable from the return code alone, and a previous version of
   * this function *did* latch on that return code -- which meant a genuine
   * one-time init failure (not just the harmless "already initialized"
   * case) got stuck "initialized" forever and silently broke every install
   * for the rest of the SceShellUI process's life.
   *
   * But always re-running it turned out to have its own failure mode:
   * installing two PKGs back to back, the second one's initialize() call
   * would silently stall for as long as the first install was actively
   * transferring (no toast, nothing in the system's own Downloads list,
   * until that first install was paused or finished) -- i.e. this
   * initialize() re-run, not our own g_install_mutex, was what was actually
   * serializing installs. nexHEN's own AppInstUtil wrapper only ever calls
   * sceAppInstUtilInitialize() once per process lifetime, which matches.
   *
   * So: keep retrying on genuine failure (rc != 0), same as before, so a
   * bad first attempt still isn't stuck forever -- but the moment it
   * returns 0, cache that and never call it again, so a second install
   * started while the first is still transferring doesn't have to wait on
   * this call at all. */
  if (!g_appinst.initialize_succeeded) {
    const int rc = g_appinst.initialize();
    if (rc == 0)
      g_appinst.initialize_succeeded = true;
  }
  return 0;
}

int install_once(const std::string &uri, const std::string &name, std::string &stage,
                 std::string &content_id_out) {
  AppInstallPkgInfo pkg_info{};
  PlayGoInfo playgo{};
  MetaInfo meta{};
  meta.uri = uri.c_str();
  meta.ex_uri = "";
  meta.playgo_scenario_id = "";
  meta.content_id = "";
  meta.content_name = name.c_str();
  meta.icon_url = "";
  const int rc = g_appinst.install_by_package(&meta, &pkg_info, &playgo);
  stage = "install";
  if (rc == 0) {
    /* Not guaranteed NUL-terminated by the ABI; force it within bounds
     * before treating it as a C string. */
    pkg_info.content_id[kContentIdSize - 1] = '\0';
    content_id_out.assign(pkg_info.content_id);
  }
  return rc;
}

} // namespace

bool has_pkg_suffix(const std::string &name) {
  if (name.size() < 5 || name.front() == '.')
    return false;
  const std::size_t start = name.size() - 4;
  return std::tolower(static_cast<unsigned char>(name[start])) == '.' &&
         std::tolower(static_cast<unsigned char>(name[start + 1])) == 'p' &&
         std::tolower(static_cast<unsigned char>(name[start + 2])) == 'k' &&
         std::tolower(static_cast<unsigned char>(name[start + 3])) == 'g';
}

PkgInstallerResult install_pkg_file(const std::string &system_path,
                                    const std::string &shellui_path,
                                    const std::string &name) {
  if (!has_pkg_suffix(name) || shellui_path.empty())
    return {false, -EINVAL, name, "args"};
  struct stat st {};
  if (::stat(shellui_path.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
    return {false, errno ? -errno : -ENOENT, name, "stat_shellui_path"};

  /* g_install_mutex protects only the one-time AppInstUtil module/symbol
   * resolution in resolve_appinst_api() -- that writes shared state
   * (g_appinst.module_id, .initialize, .install_by_package,
   * .symbols_resolved) and genuinely needs to be serialized the first time
   * two installs race each other. It must NOT be held across install_once()
   * below: sceAppInstUtilInstallByPackage() hands a PKG to the system's own
   * installer/Downloads queue, which already knows how to accept and queue
   * several packages on its own (the same queue a second PSN download would
   * land in) -- but only if our own call actually reaches it. Previously
   * this lock wrapped install_once() too, so pressing a second PKG while
   * the first was still installing blocked silently on this mutex instead
   * of registering with the system queue, and only got through once the
   * first install fully finished -- i.e. it looked like "no second
   * install until the first completes" even though the system queue itself
   * can handle both. Once resolve_appinst_api() has succeeded once,
   * g_appinst's fields are read-only for the rest of the process's life
   * (see its own comments), so concurrent install_once() calls are safe
   * without any lock. */
  static std::mutex g_install_mutex;

  std::string init_stage;
  int init_rc;
  {
    std::lock_guard<std::mutex> lock(g_install_mutex);
    init_rc = resolve_appinst_api(init_stage);
  }
  if (init_rc != 0)
    return {false, init_rc, name, init_stage};

  /* Try ShellUI's own view of the file first (the same one just stat()ed
   * above), then the real on-disk path as a fallback: PkgPathFinder's
   * analysis found firmware differences in which view AppInstUtil expects
   * for a call made from inside ShellUI. */
  std::string stage;
  std::string content_id;
  int rc = install_once(shellui_path, name, stage, content_id);
  if (rc == 0)
    return {true, 0, name, stage, content_id};
  if (!system_path.empty() && system_path != shellui_path) {
    std::string retry_stage;
    std::string retry_content_id;
    const int retry_rc = install_once(system_path, name, retry_stage, retry_content_id);
    if (retry_rc == 0)
      return {true, 0, name, "retry_system_path:" + retry_stage, retry_content_id};
    rc = retry_rc;
    stage = "retry_system_path:" + retry_stage;
  }
  return {false, rc, name, stage, {}};
}

bool get_install_status(const std::string &content_id, bool &done, double &percent,
                        int &error_code, std::string &error_desc) {
  done = false;
  percent = 0.0;
  error_code = 0;
  error_desc.clear();

  if (content_id.empty() || !g_appinst.get_install_status)
    return false;

  AppInstallStatusInstalled status{};
  const int rc = g_appinst.get_install_status(content_id.c_str(), &status);
  if (rc != 0)
    return false;

  status.status[sizeof(status.status) - 1] = '\0';

  if (status.error_info.error_code != 0) {
    status.error_info.description[sizeof(status.error_info.description) - 1] = '\0';
    error_code = status.error_info.error_code;
    error_desc.assign(status.error_info.description);
    done = true;
    return true;
  }

  if (status.total_size != 0)
    percent = static_cast<double>(status.downloaded_size) /
              static_cast<double>(status.total_size) * 100.0;

  /* "playable" is AppInstUtil's own status string for "genuinely installed
   * and ready", not just "registered" or "still transferring" -- see
   * nexHEN's own polling loop, which waits for exactly this. */
  done = std::string(status.status) == "playable";
  return true;
}
