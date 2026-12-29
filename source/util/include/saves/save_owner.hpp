/* Copyright (C) 2026 LiteHEN contributors
 *
 * Re-pointing a save's protected ownership block at a different account, so
 * a save image copied in from another account/console can be recognised as
 * valid by this one.
 *
 * A PS5 save image carries its param.sfo twice: a plain copy inside the
 * encrypted container (what a game reads), and a second, separately sealed
 * copy the save filesystem itself keeps alongside the image and checks
 * against ACCOUNT_ID/USER_ID before it will mount the save for a given
 * user. saves_service.cpp's export_save() never touches this second copy
 * (a byte-for-byte image copy is already a valid same-account backup, no
 * patch needed) -- this file is only reached by import_save(), and only for
 * a save whose owner does not already match the destination account.
 *
 * The protected block is read/written through the console's own save
 * filesystem control device, the same one the Saved Data app and "back up
 * console data to USB" use internally; this file does not touch kernel
 * memory directly. The general approach (which device, which ioctl numbers,
 * which 8-byte magic header the kernel itself defines for that block, and
 * that re-pointing ACCOUNT_ID/USER_ID is how a genuine account change is
 * done) was confirmed by reading ps5upload (github.com/phantomptr/ps5upload,
 * GPL-3.0-or-later) save_owner.c, and cross-checked against garlic-worker
 * (git.etawen.dev/earthonion/garlic-worker, GPL) which runs this exact
 * mechanism in production on jailbroken consoles -- in particular the
 * control-device candidate list and the fixed 0x8000-byte blob size the
 * ioctl expects (a smaller buffer isn't accepted with less room, it simply
 * isn't recognised). No code from either project is reproduced here, this
 * is an independent implementation against LiteHEN's own conventions
 * (litehen::ucred's set_proc_authid() in place of either project's own
 * authid-swap helper, LiteHEN's logging, LiteHEN's bounds-checking style
 * for the SFO entry table).
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace litehen::saves {

/** Reads the save image's protected param.sfo block.
 *  Returns 1 and fills `out` with the raw SFO bytes on success; 0 if the
 *  image answered but carries no such block (some firmware keeps param.sfo
 *  only as a plain file inside the container -- not an error, `out` is
 *  left untouched, the caller should fall back to that plain copy); -1 on
 *  an I/O error (control device missing, image not found, every known
 *  ioctl form refused). */
int read_protected_sfo(const std::string &image_path, std::vector<uint8_t> &out);

/** Writes `sfo` back as the image's protected block and reads it back to
 *  confirm the write took. Returns true only once the read-back matches
 *  byte-for-byte. */
bool write_protected_sfo(const std::string &image_path,
                         const std::vector<uint8_t> &sfo);

/** Reads ACCOUNT_ID (8 bytes) and USER_ID (4 bytes, which on some titles
 *  lives 4 bytes into a combined PARAMS entry instead of its own USER_ID
 *  entry) out of a parsed SFO buffer. Returns false if either key is
 *  missing or the buffer fails validation -- `account_id`/`user_id` are
 *  left untouched in that case. */
bool sfo_get_owner(const std::vector<uint8_t> &sfo, uint64_t &account_id,
                   uint32_t &user_id);

/** Overwrites ACCOUNT_ID/USER_ID in place inside `sfo`, same fallback rule
 *  as sfo_get_owner() for where USER_ID lives. Returns false (buffer left
 *  untouched) if either key is missing or the buffer fails validation. */
bool sfo_set_owner(std::vector<uint8_t> &sfo, uint64_t account_id,
                   uint32_t user_id);

} // namespace litehen::saves
