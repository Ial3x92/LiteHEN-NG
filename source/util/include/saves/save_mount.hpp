/* Copyright (C) 2026 LiteHEN contributors
 *
 * Mounting a save image to reach what's inside it, for titles whose
 * param.sfo is only a plain file in the encrypted container -- the ones
 * save_owner.hpp's protected-block path answers "no block" for (see that
 * header's read_protected_sfo()). There is nothing outside such a
 * container to re-point at a different account, so import_save() falls
 * back to this: open the destination account's own pre-existing save for
 * the same title (already valid for that account) and the just-imported
 * image (correct game content, wrong account) side by side, and copy the
 * game's own files from the second into the first, leaving the first's
 * sce_sys exactly as it already was. The destination image is
 * never asked to accept an identity it didn't already have; only its save
 * content changes, the same way the console's own save-mount APIs let any
 * running game update it.
 *
 * The mount/unmount calls below (libSceFsInternalForVsh's
 * sceFsMountSaveData/sceFsUmountSaveData, the image's unsealed 32-byte key
 * read from a fixed offset through /dev/pfsmgr) are the save filesystem's
 * own ABI, confirmed by reading ps5upload (github.com/phantomptr/ps5upload,
 * GPL-3.0-or-later) and a local, never-merged LiteHEN branch that had
 * earlier explored the same approach; no code from either is reproduced
 * here -- this is an independent implementation, structured around
 * LiteHEN's own logging and a single always-sequential mount/copy/unmount
 * flow (one image open at a time) rather than either project's own state
 * machine.
 *
 * Confirmed working on real hardware (PPSA03845, PPSA02225): the mounted
 * resign completes and the resulting save loads correctly in-game under the
 * destination account.
 *
 * Hard limitation, by design: this can only ever replace the content of a
 * save file the destination account already has under that exact name --
 * it never creates one. import_save() enforces this per sdimg_* file
 * (`needs_existing_destination_save` when no such file exists yet), not
 * just once per title: a destination that has only ever used slot
 * "sdimg_AS-000.sav" for this game will successfully receive an imported
 * AS-000.sav but not an AS-002.sav or SG01-01.sav it has never saved to
 * itself -- those specific slots must be created by playing/saving under
 * the destination account first, the same precondition ps5upload's own
 * "copy to another user" feature documents. A partial import (some
 * sdimg_* files resigned, others skipped for this reason) is expected and
 * is not itself a sign of failure; the save may still be fully usable
 * in-game if the skipped files were slots the player hadn't used yet.
 */
#pragma once

#include <string>

namespace litehen::saves {

/** Copies a title's save content from `src_image` into `dest_image` by
 *  mounting each in turn (never both at once), leaving `dest_image`'s own
 *  sce_sys untouched so the file stays recognised under whatever
 *  account it already belonged to. On success `dest_image` is rewritten
 *  in place with the new content; `src_image` is only ever read, never
 *  written back. On any failure `dest_image` is left exactly as it was
 *  (the failure happens before anything is written back, or the write-back
 *  itself is what failed and is reported as such) and `err_msg` carries a
 *  short reason. */
bool resign_via_mount_copy(const std::string &dest_image,
                           const std::string &src_image, std::string &err_msg);

} // namespace litehen::saves
