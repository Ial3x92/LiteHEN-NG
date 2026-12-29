/* Copyright (C) 2025-2026 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * Derived from onionHEN libonion_sprx — original copyright:
 *   Copyright (C) 2026 OnionHEN / LightningMods
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 3, or (at your option) any
 * later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; see the file COPYING. If not, see
 * <http://www.gnu.org/licenses/>.  */

#include <litehen/sprx_loader.hpp>

#include <litehen/log.h>
#include <litehen/proc_dmap.h>
#include <litehen/proc_query.h>
#include <litehen/pt.h>
#include <litehen/ucred.h>

#include <ps5/kernel.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <csignal>
#include <mutex>
#include <string>
#include <sys/mman.h>
#include <unistd.h>

namespace litehen::sprx {
namespace {

/* Standard FreeBSD/PS5 kernel process flags and status values (from
 * <sys/proc.h> in the PS5 payload SDK). Defined locally as plain integers
 * instead of including that header: it declares its own `struct proc`,
 * `struct mtx`, `struct sx` and `struct lock_object`, which collide with
 * this project's own hand-mapped definitions of the same names in
 * freebsd-helper.h (pulled in transitively via litehen/proc.h) -- these are
 * two different, incompatible representations of the same kernel
 * structures (one for sysctl's kinfo_proc ABI, one for raw kernel R/W
 * field-offset access), and a single translation unit can't have both. */
constexpr long kProcTraced = 0x00000800;  /* P_TRACED */
constexpr long kProcStopped = 0x00200000; /* P_STOPPED */
constexpr char kProcStateStop = 4;        /* SSTOP */

constexpr char kLoadStartModuleNid[] = "wzvqT4UqKX8";
constexpr char kPthreadCreateNid[] = "OxhIB8LB-PQ";
constexpr size_t kPageSize = 0x4000;
constexpr size_t kThreadStackSize = 0x10000;
constexpr size_t kContextOffsetPath = 0x100;
constexpr size_t kLoaderStubOffset = 0x80;
constexpr int64_t kPendingResult = INT64_MIN;
constexpr useconds_t kPostFinishGraceUs = 5000;

/*
 * Transient bootstrap stager executed at full speed via pt_call2 (ends in int3).
 * Immediately switches RSP to our dedicated 64 KiB private stack so zero bytes
 * of the interrupted target thread's stack are touched, calls pthread_create,
 * stores the return code into RemoteContext::create_rc, then traps cleanly.
 */
constexpr std::array<uint8_t, 42> kBootstrapStager = {
    0x48, 0x8B, 0x67, 0x30,       // mov rsp, [rdi+0x30]
    0x48, 0x83, 0xEC, 0x20,       // sub rsp, 0x20
    0x48, 0x89, 0x7C, 0x24, 0x10, // mov [rsp+0x10], rdi
    0x48, 0x8B, 0x47, 0x18,       // mov rax, [rdi+0x18]
    0x48, 0x89, 0xF9,             // mov rcx, rdi
    0x48, 0x8B, 0x57, 0x28,       // mov rdx, [rdi+0x28]
    0x31, 0xF6,                   // xor esi, esi
    0x48, 0x8B, 0x7F, 0x20,       // mov rdi, [rdi+0x20]
    0xFF, 0xD0,                   // call rax
    0x48, 0x8B, 0x54, 0x24, 0x10, // mov rdx, [rsp+0x10]
    0x48, 0x89, 0x42, 0x38,       // mov [rdx+0x38], rax
    0xCC                          // int3
};

/*
 * pthread start routine.  Its single argument is a RemoteContext pointer;
 * the context contains the sceKernelLoadStartModule address and path.  The
 * stub explicitly zeros arguments 2..6, stores the return value, then exits
 * normally.  No target code is injected beyond this short transient thunk.
 */
constexpr std::array<uint8_t, 59> kLoadThreadStub = {
    0x55,                         // push rbp
    0x48, 0x89, 0xE5,             // mov rbp, rsp
    0x48, 0x83, 0xE4, 0xF0,       // and rsp, -16
    0x48, 0x83, 0xEC, 0x30,       // sub rsp, 0x30
    0x48, 0x89, 0x7C, 0x24, 0x20,// mov [rsp+0x20], rdi
    0x48, 0x8B, 0x07,             // mov rax, [rdi]
    0x48, 0x8B, 0x4F, 0x08,       // mov rcx, [rdi+8]
    0x48, 0x89, 0xCF,             // mov rdi, rcx
    0x31, 0xF6,                   // xor esi, esi
    0x31, 0xD2,                   // xor edx, edx
    0x31, 0xC9,                   // xor ecx, ecx
    0x45, 0x31, 0xC0,             // xor r8d, r8d
    0x45, 0x31, 0xC9,             // xor r9d, r9d
    0xFF, 0xD0,                   // call rax
    0x48, 0x8B, 0x54, 0x24, 0x20,// mov rdx, [rsp+0x20]
    0x48, 0x89, 0x42, 0x10,       // mov [rdx+0x10], rax
    0x48, 0x89, 0xEC,             // mov rsp, rbp
    0x5D,                         // pop rbp
    0xC3                          // ret
};

struct RemoteContext {
  uint64_t load_start_module;
  uint64_t path;
  int64_t result;
  uint64_t pthread_create_fn;
  uint64_t thread_out_ptr;
  uint64_t loader_entry;
  uint64_t stager_stack_top;
  int64_t create_rc;
};

static_assert(sizeof(RemoteContext) == 64, "unexpected remote context size");
static_assert(kBootstrapStager.size() <= kLoaderStubOffset,
              "stager overlaps loader stub");

class ScopedPtrace {
public:
  explicit ScopedPtrace(pid_t pid) noexcept : pid_(pid) { (void)attach(); }

  ScopedPtrace(const ScopedPtrace &) = delete;
  ScopedPtrace &operator=(const ScopedPtrace &) = delete;

  ~ScopedPtrace() noexcept { detach(); }

  bool ready() const noexcept { return attached_; }

  bool attach() noexcept {
    if (attached_)
      return true;
    /* LiteHEN: elevate ucred to PTRACE_AUTHID for ptrace operations. */
    saved_authid_ = set_ucred_to_ptrace();
    if (saved_authid_ == 0)
      return false;
    if (pt_attach(pid_) != 0) {
      set_proc_authid(getpid(), saved_authid_);
      saved_authid_ = 0;
      return false;
    }
    attached_ = true;
    return true;
  }

  bool detach() noexcept {
    if (!attached_)
      return true;
    const bool ok = pt_detach(pid_, 0) == 0;
    attached_ = false;
    if (saved_authid_ != 0) {
      set_proc_authid(getpid(), saved_authid_);
      saved_authid_ = 0;
    }

    /* nexHEN's own plugin loader (settle_game() in its daemon) never trusts
     * a single pt_detach() call on its own: it re-reads the target's real
     * kernel process flags/state right after and, if the process is still
     * P_TRACED or was left stopped (SSTOP / P_STOPPED) without anything to
     * resume it, explicitly SIGCONTs it. LiteHEN had no equivalent check
     * here -- a game process left half-detached (still traced, or stopped
     * but no longer traced) by a failed/partial pt_detach() would look
     * completely normal for a while, since nothing else touches it again
     * until the game is actually closed. That's consistent with what's
     * been reported: closing a game via the system's own panel (killing a
     * process the kernel may still consider traced/stopped) causes a
     * silent, un-logged crash -- exactly the kind of case
     * sceLncUtilKillAppWithReason was never built to handle, and exactly
     * the case this check exists to prevent in the first place. */
    long flags = 0;
    char state = 0;
    if (litehen_proc_flags_and_state(pid_, &flags, &state)) {
      if (flags & kProcTraced) {
        LOG_WARN("sprx: pid=%d still P_TRACED after pt_detach()",
                 static_cast<int>(pid_));
      } else if (state == kProcStateStop || (flags & kProcStopped)) {
        LOG_WARN("sprx: pid=%d left stopped after unload, resuming it",
                 static_cast<int>(pid_));
        kill(pid_, SIGCONT);
      }
    }

    return ok;
  }

private:
  pid_t pid_;
  bool attached_ = false;
  uintptr_t saved_authid_ = 0;
};

LoadResult result_with(LoadStatus status, pid_t pid) noexcept {
  LoadResult result;
  result.status = status;
  result.pid = pid;
  result.underlying_status = status;
  return result;
}

std::string make_string(std::string_view value) {
  return std::string(value.data(), value.size());
}

bool read_remote_context(pid_t pid, intptr_t context_page,
                         RemoteContext *out) noexcept {
  if (!out)
    return false;
  if (litehen_proc_copyout(pid, static_cast<uint64_t>(context_page), out,
                           sizeof(*out)) == 0) {
    return true;
  }
  return kernel_proc_copyout(pid, context_page, out, sizeof(*out)) == 0;
}

int32_t decode_sce_result(int64_t raw) noexcept {
  return static_cast<int32_t>(static_cast<uint32_t>(raw));
}

} // namespace

bool PtraceSprxRuntime::find_loaded(pid_t pid, std::string_view module_name,
                                    ModuleInfo *out) const noexcept {
  if (pid <= 1 || module_name.empty() || !out)
    return false;
  const std::string name = make_string(module_name);
  uint32_t handle = 0;
  if (kernel_dynlib_handle(pid, name.c_str(), &handle) != 0 || handle == 0)
    return false;
  out->handle = handle;
  return true;
}

LoadResult PtraceSprxRuntime::load(pid_t pid, std::string_view path,
                                   std::string_view module_name,
                                   const LoadOptions &options) noexcept {
  static std::mutex mutex;
  std::lock_guard<std::mutex> lock(mutex);

  if (pid <= 1 || path.empty() || module_name.empty())
    return result_with(LoadStatus::InvalidArgument, pid);
  if (options.timeout_ms == 0 || options.poll_ms == 0 ||
      options.poll_ms > options.timeout_ms)
    return result_with(LoadStatus::InvalidArgument, pid);
  if (!litehen_proc_is_alive(pid)) {
    LOG_WARN("sprx: target not alive pid=%d", static_cast<int>(pid));
    return result_with(LoadStatus::TargetNotFound, pid);
  }

  /* Jailbreak the target process so sceKernelLoadStartModule accepts unsigned
   * modules.  Without this the kernel returns ENOEXEC (0x80020008) because
   * the game process lacks the credentials to load self-signed PRX files.
   * ScopedJail restores the original ucred when it goes out of scope. */
  struct ScopedJail {
    pid_t pid;
    uint8_t *backup;
    ScopedJail(pid_t p, uint8_t *b) noexcept : pid(p), backup(b) {}
    ~ScopedJail() noexcept { if (backup) jail_process(pid, backup); }
    ScopedJail(const ScopedJail &) = delete;
    ScopedJail &operator=(const ScopedJail &) = delete;
  };

  uint8_t *target_ucred_backup = jailbreak_process(pid);
  if (!target_ucred_backup) {
    LOG_ERROR("sprx: jailbreak_process failed pid=%d", static_cast<int>(pid));
    return result_with(LoadStatus::AttachFailed, pid);
  }
  ScopedJail jail_guard(pid, target_ucred_backup);

  ScopedPtrace session(pid);
  if (!session.ready()) {
    LOG_ERROR("sprx: ptrace attach failed pid=%d", static_cast<int>(pid));
    return result_with(LoadStatus::AttachFailed, pid);
  }

  const intptr_t load_fn = pt_resolve(pid, kLoadStartModuleNid);
  const intptr_t pthread_create_fn = pt_resolve(pid, kPthreadCreateNid);
  if (load_fn == 0 || pthread_create_fn == 0) {
    LOG_ERROR("sprx: required NID resolution failed pid=%d load=%p pthread=%p",
              static_cast<int>(pid), reinterpret_cast<void *>(load_fn),
              reinterpret_cast<void *>(pthread_create_fn));
    return result_with(LoadStatus::ResolveFailed, pid);
  }

  const intptr_t context_page = pt_mmap(
      pid, 0, kPageSize, PROT_READ | PROT_WRITE,
      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  const intptr_t code_page = pt_mmap(
      pid, 0, kPageSize, PROT_READ | PROT_WRITE,
      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  const intptr_t thread_page = pt_mmap(
      pid, 0, kThreadStackSize, PROT_READ | PROT_WRITE,
      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (context_page <= 0 || code_page <= 0 || thread_page <= 0) {
    bool cleanup_ok = true;
    if (context_page > 0)
      cleanup_ok = pt_munmap(pid, context_page, kPageSize) == 0 && cleanup_ok;
    if (code_page > 0)
      cleanup_ok = pt_munmap(pid, code_page, kPageSize) == 0 && cleanup_ok;
    if (thread_page > 0)
      cleanup_ok =
          pt_munmap(pid, thread_page, kThreadStackSize) == 0 && cleanup_ok;
    LoadResult result = result_with(LoadStatus::AllocationFailed, pid);
    result.cleanup_ok = cleanup_ok;
    if (!cleanup_ok)
      LOG_ERROR("sprx: allocation rollback failed pid=%d", static_cast<int>(pid));
    return result;
  }

  const auto cleanup = [&]() noexcept {
    bool ok = true;
    ok = pt_munmap(pid, context_page, kPageSize) == 0 && ok;
    ok = pt_munmap(pid, code_page, kPageSize) == 0 && ok;
    ok = pt_munmap(pid, thread_page, kThreadStackSize) == 0 && ok;
    return ok;
  };

  const auto fail_with_cleanup = [&](LoadStatus status) noexcept {
    LoadResult result = result_with(status, pid);
    result.cleanup_ok = cleanup();
    if (!result.cleanup_ok)
      LOG_ERROR("sprx: cleanup failed pid=%d status=%s", static_cast<int>(pid),
                load_status_name(status));
    return result;
  };

  RemoteContext context{};
  context.load_start_module = static_cast<uint64_t>(load_fn);
  context.path = static_cast<uint64_t>(context_page + kContextOffsetPath);
  context.result = kPendingResult;
  context.pthread_create_fn = static_cast<uint64_t>(pthread_create_fn);
  context.thread_out_ptr = static_cast<uint64_t>(thread_page);
  context.loader_entry = static_cast<uint64_t>(code_page + kLoaderStubOffset);
  context.stager_stack_top =
      static_cast<uint64_t>(thread_page + kThreadStackSize - 0x10);
  context.create_rc = kPendingResult;
  const std::string path_copy = make_string(path);
  if (path_copy.size() + 1 > kPageSize - kContextOffsetPath ||
      pt_copyin(pid, &context, context_page, sizeof(context)) != 0 ||
      pt_copyin(pid, path_copy.c_str(), context.path, path_copy.size() + 1) != 0 ||
      pt_copyin(pid, kBootstrapStager.data(), code_page,
                kBootstrapStager.size()) != 0 ||
      pt_copyin(pid, kLoadThreadStub.data(), code_page + kLoaderStubOffset,
                kLoadThreadStub.size()) != 0) {
    return fail_with_cleanup(LoadStatus::WriteFailed);
  }

  /* PS5 SYS_mprotect rejects adding PROT_EXEC to anonymous MAP_PRIVATE pages;
   * update the VM map entry protection through kernel_mprotect (like elfldr). */
  if (kernel_mprotect(pid, code_page, kPageSize, PROT_READ | PROT_EXEC) != 0) {
    LOG_ERROR("sprx: kernel_mprotect failed pid=%d addr=0x%lx",
              static_cast<int>(pid), static_cast<unsigned long>(code_page));
    return fail_with_cleanup(LoadStatus::ProtectFailed);
  }

  if (pt_call2(pid, code_page, static_cast<uint64_t>(context_page), 0ULL, 0ULL,
               0ULL, 0ULL, 0ULL) == -1) {
    LOG_ERROR("sprx: bootstrap stager failed pid=%d errno=%d",
              static_cast<int>(pid), errno);
    return fail_with_cleanup(LoadStatus::ThreadCreateFailed);
  }

  RemoteContext after_create{};
  after_create.create_rc = kPendingResult;
  if (pt_copyout(pid, context_page, &after_create, sizeof(after_create)) != 0 ||
      after_create.create_rc != 0) {
    LoadResult result = result_with(LoadStatus::ThreadCreateFailed, pid);
    if (after_create.create_rc != kPendingResult)
      result.remote_result = static_cast<int64_t>(
          decode_sce_result(after_create.create_rc));
    result.cleanup_ok = cleanup();
    if (!result.cleanup_ok)
      LOG_ERROR("sprx: cleanup failed pid=%d status=%s", static_cast<int>(pid),
                load_status_name(result.status));
    return result;
  }
  LOG_INFO("sprx: remote loader thread started pid=%d module=%.*s",
           static_cast<int>(pid), static_cast<int>(module_name.size()),
           module_name.data());
  if (!session.detach()) {
    LOG_ERROR("sprx: detach failed after thread creation pid=%d",
              static_cast<int>(pid));
    LoadResult result = result_with(LoadStatus::AttachFailed, pid);
    result.cleanup_ok = false;
    return result;
  }

  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(options.timeout_ms);
  bool thread_finished = false;
  int64_t raw_remote_result = kPendingResult;
  while (std::chrono::steady_clock::now() < deadline) {
    if (!litehen_proc_is_alive(pid))
      break;
    RemoteContext current{};
    current.result = kPendingResult;
    if (read_remote_context(pid, context_page, &current) &&
        current.result != kPendingResult) {
      thread_finished = true;
      raw_remote_result = current.result;
      break;
    }
    const uint64_t poll_us =
        std::min<uint64_t>(static_cast<uint64_t>(options.poll_ms) * 1000ULL,
                           5000000ULL);
    usleep(static_cast<useconds_t>(poll_us));
  }

  /* Let the 3-instruction thunk epilogue return into libkernel before unmap. */
  if (thread_finished && litehen_proc_is_alive(pid))
    usleep(kPostFinishGraceUs);

  bool cleanup_ok = true;
  if (litehen_proc_is_alive(pid)) {
    if (session.attach()) {
      RemoteContext finished{};
      finished.result = kPendingResult;
      const bool read_ok =
          pt_copyout(pid, context_page, &finished, sizeof(finished)) == 0;
      if (read_ok && finished.result != kPendingResult) {
        thread_finished = true;
        raw_remote_result = finished.result;
        cleanup_ok = cleanup();
      } else {
        cleanup_ok = false; // never unmap code while the thread runs
      }
      if (!session.detach())
        cleanup_ok = false;
    } else if (litehen_proc_is_alive(pid)) {
      LOG_ERROR("sprx: reattach failed; retaining temporary mappings pid=%d",
                static_cast<int>(pid));
      cleanup_ok = false;
    }
  }

  LoadResult result = result_with(LoadStatus::Timeout, pid);
  result.cleanup_ok = cleanup_ok;
  if (thread_finished) {
    const int32_t sce_rc = decode_sce_result(raw_remote_result);
    result.remote_result = static_cast<int64_t>(sce_rc);
    if (sce_rc >= 0) {
      ModuleInfo info{};
      result.status = LoadStatus::Loaded;
      result.underlying_status = LoadStatus::Loaded;
      result.module_handle =
          find_loaded(pid, module_name, &info)
              ? info.handle
              : static_cast<uint32_t>(sce_rc);
      LOG_INFO("sprx: remote load succeeded pid=%d module=%.*s handle=%u rc=0x%08x",
               static_cast<int>(pid), static_cast<int>(module_name.size()),
               module_name.data(), result.module_handle,
               static_cast<unsigned int>(static_cast<uint32_t>(sce_rc)));
    } else {
      result.status = LoadStatus::RemoteError;
      result.underlying_status = LoadStatus::RemoteError;
      LOG_ERROR("sprx: sceKernelLoadStartModule failed pid=%d module=%.*s rc=0x%08x",
                static_cast<int>(pid), static_cast<int>(module_name.size()),
                module_name.data(),
                static_cast<unsigned int>(static_cast<uint32_t>(sce_rc)));
    }
  } else {
    result.status = litehen_proc_is_alive(pid) ? LoadStatus::Timeout
                                               : LoadStatus::TargetExited;
    result.underlying_status = result.status;
  }

  if (!result.cleanup_ok)
    LOG_ERROR("sprx: post-load cleanup failed pid=%d status=%s",
              static_cast<int>(pid), load_status_name(result.status));

  return result;
}

/*
 * sceKernelStopUnloadModule(int handle, size_t args, const void *argp,
 *                           int flags, int *pOpt, int *pRes);
 *
 * FIXED (2026-12-20): the old NID here, kAXjVxDEOkY, was simply wrong --
 * recomputed with Sony's real NID algorithm (SHA1(symbol + the well-known
 * NID salt), then base64 with Sony's custom alphabet -- see
 * libNidResolver/source/{nid.c,sha1_x86.c}), "sceKernelStopUnloadModule"
 * hashes to QKd0qM58Qes, not kAXjVxDEOkY. The algorithm was verified
 * against two NIDs already working in this same file before trusting its
 * output here: "sceKernelLoadStartModule" -> wzvqT4UqKX8 (matches
 * kLoadStartModuleNid above) and "pthread_create" -> OxhIB8LB-PQ (matches
 * kPthreadCreateNid). This explains every "sprx: unload NID resolution
 * failed ... stop=0" seen in the field: pt_resolve() was correctly
 * failing to find a module export under a NID that was never the real
 * one for this function on any firmware.
 *
 * NID: QKd0qM58Qes
 */
constexpr char kStopUnloadModuleNid[] = "QKd0qM58Qes";

/*
 * Unload thread stub.  RemoteContext layout for unload:
 *   [0x00] stop_unload_fn   (sceKernelStopUnloadModule)
 *   [0x08] module_handle    (int, zero-extended to 64-bit)
 *   [0x10] result           (written by stub)
 *
 * sceKernelStopUnloadModule(handle, 0, NULL, 0, NULL, NULL)
 */
constexpr std::array<uint8_t, 51> kUnloadThreadStub = {
    0x55,                         // push rbp
    0x48, 0x89, 0xE5,             // mov rbp, rsp
    0x48, 0x83, 0xE4, 0xF0,       // and rsp, -16
    0x48, 0x83, 0xEC, 0x30,       // sub rsp, 0x30
    0x48, 0x89, 0x7C, 0x24, 0x20, // mov [rsp+0x20], rdi   ; save context
    0x48, 0x8B, 0x07,             // mov rax, [rdi]         ; stop_unload_fn
    0x8B, 0x7F, 0x08,             // mov edi, [rdi+8]       ; handle (int)
    0x31, 0xF6,                   // xor esi, esi           ; args = 0
    0x31, 0xD2,                   // xor edx, edx           ; argp = NULL
    0x31, 0xC9,                   // xor ecx, ecx           ; flags = 0
    0x45, 0x31, 0xC0,             // xor r8d, r8d           ; pOpt = NULL
    0x45, 0x31, 0xC9,             // xor r9d, r9d           ; pRes = NULL
    0xFF, 0xD0,                   // call rax
    0x48, 0x8B, 0x54, 0x24, 0x20, // mov rdx, [rsp+0x20]
    0x48, 0x89, 0x42, 0x10,       // mov [rdx+0x10], rax    ; result
    0x48, 0x89, 0xEC,             // mov rsp, rbp
    0x5D,                         // pop rbp
    0xC3                          // ret
};

struct UnloadContext {
  uint64_t stop_unload_fn;
  uint64_t module_handle;  /* only low 32 bits used */
  int64_t result;
  /* Fields reused from the bootstrap stager (same layout as RemoteContext): */
  uint64_t pthread_create_fn;
  uint64_t thread_out_ptr;
  uint64_t loader_entry;   /* points to kUnloadThreadStub */
  uint64_t stager_stack_top;
  int64_t create_rc;
};

static_assert(sizeof(UnloadContext) == 64, "unexpected unload context size");

UnloadResult PtraceSprxRuntime::unload(pid_t pid, std::string_view module_name,
                                       uint32_t handle,
                                       const UnloadRequest &request) noexcept {
  static std::mutex mutex;
  std::lock_guard<std::mutex> lock(mutex);

  auto reject = [&](UnloadStatus status) noexcept {
    UnloadResult r;
    r.status = status;
    r.pid = pid;
    r.module_handle = handle;
    return r;
  };

  if (pid <= 1 || handle == 0)
    return reject(UnloadStatus::InvalidArgument);
  if (!litehen_proc_is_alive(pid))
    return reject(UnloadStatus::TargetNotFound);

  /* Elevate target credentials for sceKernelStopUnloadModule. */
  struct ScopedJail {
    pid_t pid;
    uint8_t *backup;
    ScopedJail(pid_t p, uint8_t *b) noexcept : pid(p), backup(b) {}
    ~ScopedJail() noexcept { if (backup) jail_process(pid, backup); }
    ScopedJail(const ScopedJail &) = delete;
    ScopedJail &operator=(const ScopedJail &) = delete;
  };

  uint8_t *target_ucred_backup = jailbreak_process(pid);
  if (!target_ucred_backup) {
    LOG_ERROR("sprx: unload jailbreak_process failed pid=%d", static_cast<int>(pid));
    return reject(UnloadStatus::AttachFailed);
  }
  ScopedJail jail_guard(pid, target_ucred_backup);

  ScopedPtrace session(pid);
  if (!session.ready()) {
    LOG_ERROR("sprx: unload ptrace attach failed pid=%d", static_cast<int>(pid));
    return reject(UnloadStatus::AttachFailed);
  }

  const intptr_t stop_unload_fn = pt_resolve(pid, kStopUnloadModuleNid);
  const intptr_t pthread_create_fn = pt_resolve(pid, kPthreadCreateNid);
  if (stop_unload_fn == 0 || pthread_create_fn == 0) {
    LOG_ERROR("sprx: unload NID resolution failed pid=%d stop=%p pthread=%p",
              static_cast<int>(pid), reinterpret_cast<void *>(stop_unload_fn),
              reinterpret_cast<void *>(pthread_create_fn));
    return reject(UnloadStatus::ResolveFailed);
  }

  const intptr_t context_page = pt_mmap(
      pid, 0, kPageSize, PROT_READ | PROT_WRITE,
      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  const intptr_t code_page = pt_mmap(
      pid, 0, kPageSize, PROT_READ | PROT_WRITE,
      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  const intptr_t thread_page = pt_mmap(
      pid, 0, kThreadStackSize, PROT_READ | PROT_WRITE,
      MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (context_page <= 0 || code_page <= 0 || thread_page <= 0) {
    bool cleanup_ok = true;
    if (context_page > 0) cleanup_ok = pt_munmap(pid, context_page, kPageSize) == 0 && cleanup_ok;
    if (code_page > 0) cleanup_ok = pt_munmap(pid, code_page, kPageSize) == 0 && cleanup_ok;
    if (thread_page > 0) cleanup_ok = pt_munmap(pid, thread_page, kThreadStackSize) == 0 && cleanup_ok;
    UnloadResult r = reject(UnloadStatus::AllocationFailed);
    r.cleanup_ok = cleanup_ok;
    return r;
  }

  const auto cleanup = [&]() noexcept {
    bool ok = true;
    ok = pt_munmap(pid, context_page, kPageSize) == 0 && ok;
    ok = pt_munmap(pid, code_page, kPageSize) == 0 && ok;
    ok = pt_munmap(pid, thread_page, kThreadStackSize) == 0 && ok;
    return ok;
  };

  const auto fail_with_cleanup = [&](UnloadStatus status) noexcept {
    UnloadResult r = reject(status);
    r.cleanup_ok = cleanup();
    return r;
  };

  UnloadContext context{};
  context.stop_unload_fn = static_cast<uint64_t>(stop_unload_fn);
  context.module_handle = static_cast<uint64_t>(handle);
  context.result = kPendingResult;
  context.pthread_create_fn = static_cast<uint64_t>(pthread_create_fn);
  context.thread_out_ptr = static_cast<uint64_t>(thread_page);
  context.loader_entry = static_cast<uint64_t>(code_page + kLoaderStubOffset);
  context.stager_stack_top =
      static_cast<uint64_t>(thread_page + kThreadStackSize - 0x10);
  context.create_rc = kPendingResult;

  if (pt_copyin(pid, &context, context_page, sizeof(context)) != 0 ||
      pt_copyin(pid, kBootstrapStager.data(), code_page,
                kBootstrapStager.size()) != 0 ||
      pt_copyin(pid, kUnloadThreadStub.data(), code_page + kLoaderStubOffset,
                kUnloadThreadStub.size()) != 0) {
    return fail_with_cleanup(UnloadStatus::WriteFailed);
  }

  if (kernel_mprotect(pid, code_page, kPageSize, PROT_READ | PROT_EXEC) != 0) {
    LOG_ERROR("sprx: unload kernel_mprotect failed pid=%d addr=0x%lx",
              static_cast<int>(pid), static_cast<unsigned long>(code_page));
    return fail_with_cleanup(UnloadStatus::ProtectFailed);
  }

  if (pt_call2(pid, code_page, static_cast<uint64_t>(context_page), 0ULL, 0ULL,
               0ULL, 0ULL, 0ULL) == -1) {
    LOG_ERROR("sprx: unload bootstrap stager failed pid=%d errno=%d",
              static_cast<int>(pid), errno);
    return fail_with_cleanup(UnloadStatus::ThreadCreateFailed);
  }

  /* Check pthread_create result. */
  UnloadContext after_create{};
  after_create.create_rc = kPendingResult;
  if (pt_copyout(pid, context_page, &after_create, sizeof(after_create)) != 0 ||
      after_create.create_rc != 0) {
    UnloadResult r = reject(UnloadStatus::ThreadCreateFailed);
    if (after_create.create_rc != kPendingResult)
      r.remote_result = static_cast<int64_t>(
          decode_sce_result(after_create.create_rc));
    r.cleanup_ok = cleanup();
    return r;
  }

  LOG_INFO("sprx: unload thread started pid=%d module=%.*s handle=%u",
           static_cast<int>(pid), static_cast<int>(module_name.size()),
           module_name.data(), handle);

  if (!session.detach()) {
    LOG_ERROR("sprx: unload detach failed pid=%d", static_cast<int>(pid));
    UnloadResult r = reject(UnloadStatus::AttachFailed);
    r.cleanup_ok = false;
    return r;
  }

  /* Poll for completion. */
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(request.timeout_ms);
  bool thread_finished = false;
  int64_t raw_remote_result = kPendingResult;
  while (std::chrono::steady_clock::now() < deadline) {
    if (!litehen_proc_is_alive(pid))
      break;
    UnloadContext current{};
    current.result = kPendingResult;
    if (read_remote_context(pid, context_page,
                            reinterpret_cast<RemoteContext *>(&current)) &&
        current.result != kPendingResult) {
      thread_finished = true;
      raw_remote_result = current.result;
      break;
    }
    const uint64_t poll_us =
        std::min<uint64_t>(static_cast<uint64_t>(request.poll_ms) * 1000ULL,
                           5000000ULL);
    usleep(static_cast<useconds_t>(poll_us));
  }

  if (thread_finished && litehen_proc_is_alive(pid))
    usleep(kPostFinishGraceUs);

  bool cleanup_ok = true;
  if (litehen_proc_is_alive(pid)) {
    if (session.attach()) {
      UnloadContext finished{};
      finished.result = kPendingResult;
      const bool read_ok =
          pt_copyout(pid, context_page, &finished, sizeof(finished)) == 0;
      if (read_ok && finished.result != kPendingResult) {
        thread_finished = true;
        raw_remote_result = finished.result;
        cleanup_ok = cleanup();
      } else {
        cleanup_ok = false;
      }
      if (!session.detach())
        cleanup_ok = false;
    } else if (litehen_proc_is_alive(pid)) {
      LOG_ERROR("sprx: unload reattach failed pid=%d", static_cast<int>(pid));
      cleanup_ok = false;
    }
  }

  UnloadResult result;
  result.pid = pid;
  result.module_handle = handle;
  result.cleanup_ok = cleanup_ok;

  if (thread_finished) {
    const int32_t sce_rc = decode_sce_result(raw_remote_result);
    result.remote_result = static_cast<int64_t>(sce_rc);
    if (sce_rc == 0) {
      result.status = UnloadStatus::Unloaded;
      LOG_INFO("sprx: unload succeeded pid=%d module=%.*s handle=%u",
               static_cast<int>(pid), static_cast<int>(module_name.size()),
               module_name.data(), handle);
    } else {
      result.status = UnloadStatus::RemoteError;
      LOG_ERROR("sprx: sceKernelStopUnloadModule failed pid=%d handle=%u rc=0x%08x",
                static_cast<int>(pid), handle,
                static_cast<unsigned int>(static_cast<uint32_t>(sce_rc)));
    }
  } else {
    result.status = litehen_proc_is_alive(pid) ? UnloadStatus::Timeout
                                               : UnloadStatus::TargetExited;
  }

  if (!result.cleanup_ok)
    LOG_ERROR("sprx: unload cleanup failed pid=%d status=%s",
              static_cast<int>(pid), unload_status_name(result.status));

  return result;
}

} // namespace litehen::sprx
