/* Copyright (C) 2026 LiteHEN contributors
 *
 * Save-data export and import: enumerate saves from the console's own
 * savedata.db, copy a save's encrypted image file unmodified to a USB
 * drive (export_save()), and bring one back in, re-pointed at the
 * destination account when needed and registered in savedata.db
 * (import_save()).
 *
 * Neither direction mounts or decrypts a save's actual contents. A PS5 save
 * image (/user/home/<uid>/savedata_prospero/<title_id>/sdimg_<dir_name>) is
 * a self-contained encrypted container: copying it byte-for-byte is enough
 * to move it to another console or restore it later, exactly like the
 * console's own "back up console data to USB" feature does. What import
 * additionally needs -- re-pointing a save at a different account, and
 * making the console's own save-data database aware of a file it did not
 * create itself -- is handled through the save's separate, unencrypted
 * ownership block and savedata.db directly (see save_owner.hpp); this file
 * still never reads or writes anything inside the encrypted container.
 *
 * The real path layout, the "a raw image copy is a valid backup" fact, and
 * (for import) the general approach to re-ownership and db registration
 * are adapted from ps5upload (github.com/phantomptr/ps5upload,
 * GPL-3.0-or-later) save_owner.c / runtime.c by phantomptr, reworked to
 * LiteHEN's own conventions. The save export/import feature itself -- the
 * in-toolbox workflow of backing a save up to USB and importing a save zip
 * re-signed to a chosen local profile -- is LiteHEN's own idea, built on top
 * of that ps5upload resign primitive.
 */
#pragma once

#include <string>

namespace litehen::saves {

enum class SavesStatus : int {
  Ok = 0,
  NotFound,   // no savedata.db, or no row for the requested save
  Io,         // could not read the source image or write the destination
  NoUsb,      // the requested USB index is not mounted
  Rejected,   // bad/unsafe input, or too many/too large save files
};

/** Every game with at least one save on this console, across every local
 *  user, grouped by title (one entry per game, not per save slot), as a
 *  JSON array:
 *  [{"uid":"<8 hex>","tid":"<title id>","title":"...","count":3}].
 *  `count` is how many sdimg_* files that game has in savedata.db (a game
 *  can have several save slots/files; export_save() below sends all of
 *  them). Returns 0 on success (even when the array is empty), -1 on I/O
 *  failure. */
int list_saves_json(std::string &out_json);

/** Mounted USB mass-storage slots as a JSON array: [{"index":0},{"index":2}]. */
int list_usb_json(std::string &out_json);

/** Every <title_id>.zip sitting at the root of a mounted USB drive -- the
 *  exact layout export_save() writes -- across every mounted slot, as a
 *  JSON array: [{"tid":"CUSA00000","usb_index":0}, ...]. Candidates whose
 *  file name does not pass the same safe-component check import_save()
 *  itself applies are silently skipped (so this list and what import_save()
 *  will actually accept never disagree). Returns 0 on success (even when
 *  the array is empty), -1 on I/O failure. */
int list_import_candidates_json(std::string &out_json);

/** Every local user id with a savedata.db on this console, as a JSON array:
 *  [{"uid":"<8 hex>"}, ...] -- the destination-profile choices for
 *  import_save(). Returns 0 on success (even when the array is empty), -1
 *  on I/O failure. */
int list_local_uids_json(std::string &out_json);

/** Zips every sdimg_* file found under
 *  /user/home/<uid>/savedata_prospero/<title_id>/ (a game can have more than
 *  one: several save slots/files) into a single archive
 *  /usbN/<title_id>.zip, one stored entry per file. `usb_index` is 0-3.
 *  `out_msg` carries the zip file name and file count on success, or a
 *  short diagnostic on failure. */
SavesStatus export_save(const std::string &uid, const std::string &title_id,
                        int usb_index, std::string &out_msg);

/** The reverse of export_save(): reads /usbN/<title_id>.zip (the exact
 *  layout export_save() writes), extracts each sdimg_* entry straight to
 *  its real, final path under
 *  /user/home/<uid>/savedata_prospero/<title_id>/ (the protected-block
 *  device resolves images by that real path and refuses one sitting
 *  anywhere else, even a temporary staging copy with identical bytes),
 *  re-points it at `uid`'s own account there if its current owner doesn't
 *  already match (see save_owner.hpp), then registers it in this
 *  console's savedata.db. Re-owning needs an account to re-own *to*: `uid`
 *  must already have at least one save of its own on this console
 *  (SavesStatus::Rejected, "no_existing_account_to_match" otherwise --
 *  importing a save for a brand-new profile with zero prior saves is not
 *  supported, there is nothing to confirm the right account id against).
 *  Any file an import would replace is backed up first and restored if
 *  that file fails at any step, so a bad import can only replace a save
 *  with itself, never leave it missing or half-written; a failure on one
 *  file does not affect the others. `out_msg` reports how many of the
 *  zip's files made it in, e.g. "CUSA00000 (2/3 file)". */
SavesStatus import_save(const std::string &uid, const std::string &title_id,
                        int usb_index, std::string &out_msg);

} // namespace litehen::saves
