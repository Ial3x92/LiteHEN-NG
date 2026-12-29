/* Copyright (C) 2026 LiteHEN contributors — see save_mount.hpp */
#include "saves/save_mount.hpp"
#include <string>

#include <litehen/log.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <mutex>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace litehen::saves {
namespace {

/* libSceFsInternalForVsh's own ABI (linked in util's CMakeLists as
 * SceFsInternalForVsh); no public SDK header declares it, so it is
 * declared here exactly as the running system exports it -- a function
 * signature and a struct layout, not creative text. */
extern "C" {
struct SceFsMountSaveDataOpt {
  uint8_t reserved;
  char *budgetid;
};
struct SceFsUmountSaveDataOpt {
  uint8_t dummy;
};
int sceFsInitMountSaveDataOpt(SceFsMountSaveDataOpt *opt);
int sceFsMountSaveData(SceFsMountSaveDataOpt *opt, const char *image,
                       const char *mount_point, uint8_t *key);
int sceFsInitUmountSaveDataOpt(SceFsUmountSaveDataOpt *opt);
int sceFsUmountSaveData(SceFsUmountSaveDataOpt *opt, const char *mount_point,
                        int handle, int ignore);
}

constexpr const char *kMountPoint = "/data/LiteHEN/save_resign/mount";
constexpr const char *kWorkingCopyDir = "/data/LiteHEN/save_resign/open";
constexpr const char *kStageDir = "/data/LiteHEN/save_resign/stage";
/* Never two save-mount calls in flight at once -- Sony's own mount/unmount
 * is documented elsewhere (see save_mount.hpp) as unsafe to call
 * concurrently with itself. */
std::mutex g_sony_call_lock;

void make_dirs(const std::string &path) {
  std::string cur;
  for (size_t i = 1; i < path.size(); i++) {
    if (path[i] == '/') {
      cur = path.substr(0, i);
      mkdir(cur.c_str(), 0777);
    }
  }
  mkdir(path.c_str(), 0777);
}

/* Best-effort recursive delete, used only for our own working directories
 * under /data/LiteHEN/save_resign -- never for anything under /user/home. */
void remove_tree(const std::string &path) {
  struct stat st {};
  if (lstat(path.c_str(), &st) != 0)
    return;
  if (!S_ISDIR(st.st_mode)) {
    unlink(path.c_str());
    return;
  }
  DIR *d = opendir(path.c_str());
  if (!d) {
    rmdir(path.c_str());
    return;
  }
  while (struct dirent *e = readdir(d)) {
    const std::string name = e->d_name;
    if (name == "." || name == "..")
      continue;
    remove_tree(path + "/" + name);
  }
  closedir(d);
  rmdir(path.c_str());
}

bool copy_file_bytes(const std::string &src, const std::string &dst) {
  int sfd = open(src.c_str(), O_RDONLY);
  if (sfd < 0)
    return false;
  int dfd = open(dst.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (dfd < 0) {
    close(sfd);
    return false;
  }
  std::vector<uint8_t> buf(256 * 1024);
  bool ok = true;
  for (;;) {
    const ssize_t n = read(sfd, buf.data(), buf.size());
    if (n < 0) {
      ok = false;
      break;
    }
    if (n == 0)
      break;
    ssize_t off = 0;
    while (off < n) {
      const ssize_t w = write(dfd, buf.data() + off, static_cast<size_t>(n - off));
      if (w <= 0) {
        ok = false;
        break;
      }
      off += w;
    }
    if (!ok)
      break;
  }
  if (ok && fsync(dfd) != 0)
    ok = false;
  close(sfd);
  close(dfd);
  return ok;
}

/* Copies every regular file under `src_root`, recursively, into the same
 * relative path under `dst_root` (directories created as needed). When
 * `skip_relpath` is non-empty, the one entry matching it exactly is left
 * alone in the destination (not copied, not removed) -- used to keep the
 * destination's own sce_sys/param.sfo untouched. */
bool copy_tree(const std::string &src_root, const std::string &dst_root,
               const std::string &skip_relpath, const std::string &rel = "") {
  const std::string src_dir = rel.empty() ? src_root : src_root + "/" + rel;
  DIR *d = opendir(src_dir.c_str());
  if (!d)
    return rel.empty() ? false : true; /* a missing subdir is not fatal past the root */
  bool ok = true;
  while (struct dirent *e = readdir(d)) {
    const std::string name = e->d_name;
    if (name == "." || name == "..")
      continue;
    const std::string child_rel = rel.empty() ? name : rel + "/" + name;
    if (child_rel == skip_relpath)
      continue;
    const std::string src_path = src_root + "/" + child_rel;
    struct stat st {};
    if (lstat(src_path.c_str(), &st) != 0) {
      ok = false;
      continue;
    }
    const std::string dst_path = dst_root + "/" + child_rel;
    if (S_ISDIR(st.st_mode)) {
      make_dirs(dst_path);
      if (!copy_tree(src_root, dst_root, skip_relpath, child_rel))
        ok = false;
    } else if (S_ISREG(st.st_mode)) {
      make_dirs(dst_path.substr(0, dst_path.find_last_of('/')));
      if (!copy_file_bytes(src_path, dst_path))
        ok = false;
    }
    /* Symlinks, devices, etc. do not occur inside a real save image; any
     * such entry is silently skipped rather than guessed at. */
  }
  closedir(d);
  return ok;
}

/* The unsealed 32-byte key of a save image, read from the image itself at
 * a fixed offset through /dev/pfsmgr -- the same call the console's own
 * shell makes before it can mount a save it did not just create. */
bool unseal_key(const std::string &image, uint8_t out_key[32]) {
  uint8_t buf[0x100] = {0};
  int fd = open(image.c_str(), O_RDONLY);
  if (fd < 0)
    return false;
  const ssize_t r = pread(fd, buf, 0x60, 0x800);
  close(fd);
  if (r != 0x60)
    return false;
  int pfsmgr = open("/dev/pfsmgr", O_RDWR);
  if (pfsmgr < 0)
    return false;
  const int rc = ioctl(pfsmgr, 0xc0845302, buf);
  close(pfsmgr);
  if (rc < 0)
    return false;
  std::memcpy(out_key, buf + 0x60, 32);
  return true;
}

/* Mounts `image` (a real file, read from `image` and written back to it on
 * unmount_image() if its working copy changed) at kMountPoint. Only one
 * image may be mounted at a time -- the caller is responsible for
 * unmount_image() before mounting another. */
bool mount_image(const std::string &image, std::string &working_copy,
                 std::string &err_msg) {
  make_dirs(kWorkingCopyDir);
  make_dirs(kMountPoint);
  const std::string base = image.substr(image.find_last_of('/') + 1);
  working_copy = std::string(kWorkingCopyDir) + "/" + base;
  if (!copy_file_bytes(image, working_copy)) {
    err_msg = "could not stage a working copy of " + image;
    return false;
  }
  uint8_t key[32];
  if (!unseal_key(working_copy, key)) {
    err_msg = "could not unseal the save image's key";
    unlink(working_copy.c_str());
    return false;
  }
  SceFsMountSaveDataOpt opt{};
  std::lock_guard<std::mutex> lock(g_sony_call_lock);
  sceFsInitMountSaveDataOpt(&opt);
  char budget[] = "system";
  opt.budgetid = budget;
  errno = 0;
  const int rc = sceFsMountSaveData(&opt, working_copy.c_str(), kMountPoint, key);
  const int e = errno;
  std::memset(key, 0, sizeof key);
  if (rc < 0) {
    err_msg = "sceFsMountSaveData failed: rc=" + std::to_string(rc) +
              " errno=" + std::to_string(e);
    unlink(working_copy.c_str());
    return false;
  }
  return true;
}

/* Unmounts kMountPoint. If `write_back_to` is non-empty and the working
 * copy's content changed since mount_image(), the working copy is written
 * back over that path atomically (temp file + rename, same directory);
 * otherwise the working copy is simply discarded. */
bool unmount_image(const std::string &working_copy, const std::string &write_back_to,
                   std::string &err_msg) {
  SceFsUmountSaveDataOpt opt{};
  {
    std::lock_guard<std::mutex> lock(g_sony_call_lock);
    sceFsInitUmountSaveDataOpt(&opt);
    errno = 0;
    const int rc = sceFsUmountSaveData(&opt, kMountPoint, 0, 0);
    const int e = errno;
    if (rc < 0 && e != EINVAL && e != ENOENT) {
      err_msg = "sceFsUmountSaveData failed: rc=" + std::to_string(rc) +
                " errno=" + std::to_string(e);
      return false;
    }
  }
  sync();
  bool ok = true;
  if (!write_back_to.empty()) {
    const std::string tmp = write_back_to + ".literesign-tmp";
    if (!copy_file_bytes(working_copy, tmp)) {
      unlink(tmp.c_str());
      err_msg = "could not stage the write-back for " + write_back_to;
      ok = false;
    } else {
      struct stat ist {};
      if (stat(write_back_to.c_str(), &ist) == 0)
        chmod(tmp.c_str(), ist.st_mode & 07777);
      if (rename(tmp.c_str(), write_back_to.c_str()) != 0) {
        unlink(tmp.c_str());
        err_msg = "could not replace " + write_back_to + " with the resigned copy";
        ok = false;
      }
    }
  }
  unlink(working_copy.c_str());
  return ok;
}

} // namespace

bool resign_via_mount_copy(const std::string &dest_image,
                           const std::string &src_image, std::string &err_msg) {
  LOG_DEBUG("save_mount: resign_via_mount_copy dest=%s src=%s", dest_image.c_str(),
            src_image.c_str());
  remove_tree(kStageDir);
  make_dirs(kStageDir);

  std::string src_copy;
  if (!mount_image(src_image, src_copy, err_msg)) {
    LOG_WARN("save_mount: could not mount the source image: %s", err_msg.c_str());
    remove_tree(kStageDir);
    return false;
  }
  const bool staged = copy_tree(kMountPoint, kStageDir, "");
  std::string unmount_err;
  /* The source is only ever read here: no write_back_to, so unmount_image()
   * never touches src_image itself regardless of what staged says. */
  unmount_image(src_copy, "", unmount_err);
  if (!staged) {
    err_msg = "could not read the imported save's content";
    LOG_WARN("save_mount: %s", err_msg.c_str());
    remove_tree(kStageDir);
    return false;
  }

  std::string dest_copy;
  if (!mount_image(dest_image, dest_copy, err_msg)) {
    LOG_WARN("save_mount: could not mount the destination image: %s", err_msg.c_str());
    remove_tree(kStageDir);
    return false;
  }
  /* The whole sce_sys directory is the destination's own, never the
   * imported save's: it carries not just param.sfo but whatever else the
   * console keeps there tied to that account (icons, keystone, ...), so
   * it is excluded wholesale rather than file by file. Confirmed against
   * ps5upload's own save_copy.rs, which does the same for its "copy to
   * another user" feature: strips sce_sys from what it reads out of the
   * source before filling the target. */
  const bool copied = copy_tree(kStageDir, kMountPoint, "sce_sys");
  if (!copied) {
    std::string discard_err;
    unmount_image(dest_copy, "", discard_err); /* leave dest_image untouched */
    err_msg = "could not write the imported content into the destination save";
    LOG_WARN("save_mount: %s", err_msg.c_str());
    remove_tree(kStageDir);
    return false;
  }
  const bool wrote_back = unmount_image(dest_copy, dest_image, err_msg);
  remove_tree(kStageDir);
  if (!wrote_back) {
    LOG_WARN("save_mount: write-back failed: %s", err_msg.c_str());
    return false;
  }
  LOG_DEBUG("save_mount: resign_via_mount_copy ok, %s updated in place",
            dest_image.c_str());
  return true;
}

} // namespace litehen::saves
