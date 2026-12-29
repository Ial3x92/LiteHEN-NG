/* Copyright (C) 2026 LiteHEN contributors — see save_owner.hpp */
#include "saves/save_owner.hpp"
#include <string>
#include <vector>

#include <litehen/log.h>
#include <litehen/ucred.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <sys/ioctl.h>
#include <unistd.h>

namespace litehen::saves {
namespace {

/* ── The save filesystem's own protected-block device ─────────────────────
 * Two command pairs exist across firmware revisions; which one a given
 * console answers is not known ahead of time, so both are tried in turn.
 * These values (device paths, ioctl numbers, the 8-byte header the kernel
 * itself stamps on the block) are the kernel's own ABI, not anyone's
 * original code -- see save_owner.hpp for how they were confirmed. */
constexpr unsigned long kParamReadA = 0xC0189111UL;
constexpr unsigned long kParamWriteA = 0x80189112UL;
constexpr unsigned long kParamReadB = 0xC0209116UL;
constexpr unsigned long kParamWriteB = 0x80209118UL;
constexpr uint64_t kSaveToolAuthId = 0x4800000000000010ULL;
/* The control device always wants exactly this many bytes, regardless of
 * how much of it a given SFO actually fills -- a smaller buffer here isn't
 * "fine, just less room", it's a size the ioctl doesn't recognise at all. */
constexpr size_t kParamBlobBytes = 0x8000;
/* Extra, unused slack allocated after the blob the control device is told
 * about (kParamBlobBytes), filled with a known pattern before every call
 * and checked after: if a given console's driver ever writes past the size
 * it was asked for, this catches it in the slack instead of in whatever
 * heap allocation happens to sit next, and the corrupted-guard log line
 * below is the proof of it rather than a guess. */
constexpr size_t kParamGuardBytes = 0x8000;
constexpr uint8_t kParamGuardFill = 0xA5;
constexpr size_t kParamHeadBytes = 20;     /* "PS5PARAM" header: magic, ver, size, sfo offset */
constexpr char kParamMagic[8] = {'P', 'S', '5', 'P', 'A', 'R', 'A', 'M'};
/* Which one of these answers varies by firmware/model; all five are tried
 * in turn. Order doesn't matter for correctness, only for how many opens a
 * console needs before landing on its own. */
const char *const kParamDevices[] = {"/dev/pfsctl", "/dev/pfsmgr", "/dev/devpfs.ctl",
                                     "/dev/pfs", "/dev/pfsctldev"};

struct ParamArg {
  const char *path;
  void *buf;
  uint32_t size;
  uint32_t pad;
  /* The control device writes a full 64-bit value through this pointer,
   * not a 32-bit int: an `int*` here (an earlier guess, matching the
   * pointer slot's own size but not what gets written through it) let the
   * driver's write run 4 bytes past a stack variable only sized for half
   * of it -- a small, silent stack smash that only crashed once the
   * caller's frame was actually unwound through, which is exactly what
   * real-hardware testing showed: the ioctl itself reporting success,
   * then a crash a few instructions later with nothing in between. */
  uint64_t *out;
};

uint32_t rd32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}
void wr32(uint8_t *p, uint32_t v) {
  for (int i = 0; i < 4; i++)
    p[i] = (uint8_t)(v >> (8 * i));
}

/* One pass over both devices and both ioctl forms, under the process's
 * current identity. 0 on an answer (`empty` set when it answered "no
 * block" or "not supported", which both mean the same thing here: this
 * image keeps param.sfo as a plain file instead); -errno otherwise. */
int param_pass(const char *image, uint8_t *blob, bool write, bool &empty) {
  int last = ENOENT;
  for (const char *dev : kParamDevices) {
    LOG_DEBUG("save_owner: param_pass: opening %s (write=%d) for %s", dev, write,
              image);
    int fd = open(dev, O_RDONLY);
    if (fd < 0 && errno == EACCES)
      fd = open(dev, O_RDWR);
    if (fd < 0) {
      last = errno;
      LOG_DEBUG("save_owner: param_pass: %s open failed, errno=%d (%s)", dev, last,
                strerror(last));
      continue;
    }
    LOG_DEBUG("save_owner: param_pass: %s opened fd=%d", dev, fd);
    const unsigned long cmds[2] = {write ? kParamWriteB : kParamReadB,
                                    write ? kParamWriteA : kParamReadA};
    for (unsigned long cmd : cmds) {
      uint64_t out_val = 0;
      ParamArg arg{};
      arg.path = image;
      arg.buf = blob;
      arg.size = static_cast<uint32_t>(kParamBlobBytes);
      arg.out = &out_val;
      if (!write)
        memset(blob, 0, kParamBlobBytes);
      errno = 0;
      LOG_DEBUG("save_owner: param_pass: %s ioctl cmd=0x%lx about to run", dev, cmd);
      const int rc = ioctl(fd, cmd, &arg);
      LOG_DEBUG("save_owner: param_pass: %s ioctl cmd=0x%lx returned rc=%d errno=%d",
                dev, cmd, rc, rc < 0 ? errno : 0);
      if (rc < 0) {
        last = errno ? errno : EIO;
        if (last == EOPNOTSUPP || last == ENOTSUP)
          empty = true;
        continue;
      }
      if (!write && memcmp(blob, kParamMagic, 8) != 0) {
        LOG_DEBUG("save_owner: param_pass: %s cmd=0x%lx answered, no magic -> empty",
                  dev, cmd);
        empty = true;
        continue;
      }
      LOG_DEBUG("save_owner: param_pass: %s cmd=0x%lx ok", dev, cmd);
      close(fd);
      return 0;
    }
    close(fd);
  }
  return empty ? 0 : -last;
}

/* Normal identity first; if the kernel refuses (EPERM/EACCES), briefly
 * borrow the identity the console's own save tool holds, try once more,
 * then always give the original identity back before returning. Guarded
 * so two import requests never interleave their identity swap. */
int param_call(const char *image, uint8_t *blob, bool write, bool &empty) {
  static std::mutex swap_lock;
  empty = false;
  LOG_DEBUG("save_owner: param_call: first pass (own identity) for %s write=%d",
            image, write);
  int r = param_pass(image, blob, write, empty);
  LOG_DEBUG("save_owner: param_call: first pass returned r=%d empty=%d", r, empty);
  if (r == 0 || (r != -EPERM && r != -EACCES))
    return r;
  std::lock_guard<std::mutex> lock(swap_lock);
  uintptr_t saved = set_proc_authid(getpid(), kSaveToolAuthId);
  if (saved == 0) {
    LOG_WARN("save_owner: could not borrow the save-tool identity for %s", image);
    return r;
  }
  LOG_DEBUG("save_owner: retrying %s as the save tool", image);
  r = param_pass(image, blob, write, empty);
  LOG_DEBUG("save_owner: param_call: second pass (borrowed identity) returned r=%d "
            "empty=%d",
            r, empty);
  set_proc_authid(getpid(), saved);
  return r;
}

/* ── Bounds-checked SFO entry lookup (own implementation; see the header
 * comment in util/include/sfo.hpp for the same on-disk format) ──────────
 * Every offset/length below is kept in a 64-bit accumulator before any
 * comparison against `size`, specifically so a crafted/garbled field can
 * never wrap the check the way a 32-bit sum could. */
constexpr size_t kSfoHead = 20;
constexpr size_t kSfoEntry = 16;

bool sfo_find(const uint8_t *buf, size_t size, const char *key,
             size_t &data_off, uint32_t &data_len) {
  if (!buf || size < kSfoHead || memcmp(buf, "\0PSF", 4) != 0)
    return false;
  const uint64_t key_tab = rd32(buf + 8);
  const uint64_t data_tab = rd32(buf + 12);
  const uint64_t count = rd32(buf + 16);
  if (key_tab >= data_tab || data_tab > size)
    return false;
  if (key_tab < kSfoHead + count * kSfoEntry)
    return false; /* the entry table itself must fit before the key table */

  for (uint64_t i = 0; i < count; i++) {
    const uint8_t *ent = buf + kSfoHead + i * kSfoEntry;
    const uint64_t key_off = key_tab + (uint64_t)(ent[0] | (ent[1] << 8));
    const uint32_t len = rd32(ent + 4);
    const uint32_t cap = rd32(ent + 8);
    const uint64_t value_off = data_tab + rd32(ent + 12);
    if (key_off >= data_tab || len > cap)
      continue;
    if (value_off > size || (uint64_t)cap > size - value_off)
      continue;
    if (!memchr(buf + key_off, 0, (size_t)(data_tab - key_off)))
      continue;
    if (strcmp(reinterpret_cast<const char *>(buf + key_off), key) != 0)
      continue;
    data_off = (size_t)value_off;
    data_len = len;
    return true;
  }
  return false;
}

/* blob is allocated kParamBlobBytes + kParamGuardBytes long; the control
 * device is only ever told about (and only ever meant to touch) the first
 * kParamBlobBytes. Call before handing blob.data() to param_call(), and
 * check_guard() after, regardless of the call's own result -- a corrupted
 * guard means the driver wrote past what it was asked for, whether or not
 * it also happened to report success. */
void arm_guard(std::vector<uint8_t> &blob) {
  std::fill(blob.begin() + kParamBlobBytes, blob.end(), kParamGuardFill);
}
bool check_guard(const std::vector<uint8_t> &blob, const char *image_path) {
  for (size_t i = kParamBlobBytes; i < blob.size(); i++) {
    if (blob[i] != kParamGuardFill) {
      LOG_ERROR("save_owner: %s: control device wrote past the %zu byte(s) it was "
                "told about (guard byte %zu is 0x%02x, expected 0x%02x) -- this is "
                "heap corruption, not a clean failure",
                image_path, kParamBlobBytes, i - kParamBlobBytes, blob[i],
                kParamGuardFill);
      return false;
    }
  }
  return true;
}

} // namespace

int read_protected_sfo(const std::string &image_path, std::vector<uint8_t> &out) {
  if (image_path.empty())
    return -1;
  LOG_DEBUG("save_owner: read_protected_sfo(%s) starting", image_path.c_str());
  std::vector<uint8_t> blob(kParamBlobBytes + kParamGuardBytes, 0);
  arm_guard(blob);
  bool empty = false;
  int r = param_call(image_path.c_str(), blob.data(), /*write=*/false, empty);
  check_guard(blob, image_path.c_str());
  LOG_DEBUG("save_owner: read_protected_sfo(%s) param_call returned r=%d empty=%d",
            image_path.c_str(), r, empty);
  if (r != 0) {
    LOG_WARN("save_owner: read_protected_sfo(%s) failed: %s", image_path.c_str(),
             strerror(-r));
    return -1;
  }
  if (empty)
    return 0;
  const uint32_t ver = rd32(blob.data() + 8);
  const uint32_t sfo_size = rd32(blob.data() + 12);
  const uint32_t sfo_off = rd32(blob.data() + 16);
  LOG_DEBUG("save_owner: read_protected_sfo(%s) ver=%u sfo_size=%u sfo_off=%u",
            image_path.c_str(), ver, sfo_size, sfo_off);
  if (ver != 0 || sfo_size == 0 || sfo_off < kParamHeadBytes ||
      (uint64_t)sfo_off + sfo_size > kParamBlobBytes) {
    LOG_ERROR("save_owner: %s answered a malformed protected block", image_path.c_str());
    return -1;
  }
  out.assign(blob.begin() + sfo_off, blob.begin() + sfo_off + sfo_size);
  LOG_DEBUG("save_owner: read_protected_sfo(%s) ok, %zu sfo byte(s)",
            image_path.c_str(), out.size());
  return 1;
}

bool write_protected_sfo(const std::string &image_path,
                         const std::vector<uint8_t> &sfo) {
  if (image_path.empty() || sfo.empty() ||
      kParamHeadBytes + sfo.size() > kParamBlobBytes)
    return false;
  std::vector<uint8_t> blob(kParamBlobBytes + kParamGuardBytes, 0);
  memcpy(blob.data(), kParamMagic, 8);
  wr32(blob.data() + 8, 0);
  wr32(blob.data() + 12, static_cast<uint32_t>(sfo.size()));
  wr32(blob.data() + 16, static_cast<uint32_t>(kParamHeadBytes));
  memcpy(blob.data() + kParamHeadBytes, sfo.data(), sfo.size());
  arm_guard(blob);

  bool empty = false;
  int r = param_call(image_path.c_str(), blob.data(), /*write=*/true, empty);
  check_guard(blob, image_path.c_str());
  if (r != 0) {
    LOG_ERROR("save_owner: write_protected_sfo(%s) failed: %s", image_path.c_str(),
              strerror(-r));
    return false;
  }

  std::vector<uint8_t> check;
  if (read_protected_sfo(image_path, check) != 1 || check != sfo) {
    LOG_ERROR("save_owner: write_protected_sfo(%s) did not verify on read-back",
              image_path.c_str());
    return false;
  }
  return true;
}

bool sfo_get_owner(const std::vector<uint8_t> &sfo, uint64_t &account_id,
                   uint32_t &user_id) {
  size_t acc_off = 0, user_off = 0;
  uint32_t acc_len = 0, user_len = 0;
  if (!sfo_find(sfo.data(), sfo.size(), "ACCOUNT_ID", acc_off, acc_len) || acc_len < 8)
    return false;
  if (sfo_find(sfo.data(), sfo.size(), "USER_ID", user_off, user_len) && user_len >= 4) {
    /* user_off already points at USER_ID's own data. */
  } else if (sfo_find(sfo.data(), sfo.size(), "PARAMS", user_off, user_len) &&
             user_len >= 8) {
    user_off += 4; /* USER_ID lives 4 bytes into the combined PARAMS blob. */
  } else {
    return false;
  }
  account_id = 0;
  for (int i = 0; i < 8; i++)
    account_id |= (uint64_t)sfo[acc_off + i] << (8 * i);
  user_id = rd32(sfo.data() + user_off);
  return true;
}

bool sfo_set_owner(std::vector<uint8_t> &sfo, uint64_t account_id, uint32_t user_id) {
  size_t acc_off = 0, user_off = 0;
  uint32_t acc_len = 0, user_len = 0;
  if (!sfo_find(sfo.data(), sfo.size(), "ACCOUNT_ID", acc_off, acc_len) || acc_len < 8)
    return false;
  if (sfo_find(sfo.data(), sfo.size(), "USER_ID", user_off, user_len) && user_len >= 4) {
    /* as above */
  } else if (sfo_find(sfo.data(), sfo.size(), "PARAMS", user_off, user_len) &&
             user_len >= 8) {
    user_off += 4;
  } else {
    return false;
  }
  for (int i = 0; i < 8; i++)
    sfo[acc_off + i] = (uint8_t)(account_id >> (8 * i));
  wr32(sfo.data() + user_off, user_id);
  return true;
}

} // namespace litehen::saves
