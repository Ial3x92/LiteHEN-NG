/* Copyright (C) 2025 etaHEN / LightningMods
   Copyright (C) 2026 ItsJokerZz
   Copyright (C) 2026 LiteHEN contributors

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file COPYING. If not, see
<http://www.gnu.org/licenses/>.

Ported from nexHEN's shellui/hbc/ (etaHEN origin). */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string_view>

/*
 * Hermes HBC semantic parser.
 *
 * Provides firmware-agnostic navigation of the Hermes bytecode format used by
 * HomeUI bundles from firmware 9.00 onwards. All section offsets are derived
 * from the HBC header at runtime; no firmware-specific profiles are needed.
 */

namespace litehen::hermes {

/* ── Opcode constants ──────────────────────────────────────────────────── */

inline constexpr unsigned char kOpNewObjectWithBuffer = 0x01;
inline constexpr unsigned char kOpNewObject            = 0x03;
inline constexpr unsigned char kOpMov                  = 0x08;
inline constexpr unsigned char kOpGetEnvironment       = 0x29;
inline constexpr unsigned char kOpStoreToEnvironment   = 0x2a;
inline constexpr unsigned char kOpLoadFromEnvironment  = 0x2e;
inline constexpr unsigned char kOpCreateEnvironment    = 0x32;
inline constexpr unsigned char kOpGetByIdShort         = 0x34;
inline constexpr unsigned char kOpGetById              = 0x35;
inline constexpr unsigned char kOpPutById              = 0x39;
inline constexpr unsigned char kOpPutNewOwnByIdShort   = 0x3d;
inline constexpr unsigned char kOpPutNewOwnById        = 0x3e;
inline constexpr unsigned char kOpGetByVal             = 0x47;
inline constexpr unsigned char kOpCall1                = 0x4f;
inline constexpr unsigned char kOpCall2                = 0x51;
inline constexpr unsigned char kOpCall3                = 0x52;
inline constexpr unsigned char kOpRet                  = 0x5a;
inline constexpr unsigned char kOpCreateClosure        = 0x62;
inline constexpr unsigned char kOpLoadConstInt         = 0x6d;
inline constexpr unsigned char kOpLoadConstString      = 0x71;
inline constexpr unsigned char kOpLoadConstUndefined   = 0x74;
inline constexpr unsigned char kOpLoadConstTrue        = 0x76;
inline constexpr unsigned char kOpLoadConstZero        = 0x78;

/* ── Literal kind tags ─────────────────────────────────────────────────── */

inline constexpr unsigned char kLiteralLongString  = 4;
inline constexpr unsigned char kLiteralShortString = 5;
inline constexpr unsigned char kLiteralByteString  = 6;

/* ── Layout constants ──────────────────────────────────────────────────── */

inline constexpr size_t kFunctionHeaderSize  = 16;
inline constexpr size_t kStringOffsetBits    = 23;
inline constexpr size_t kFooterSha1Size      = 20;
inline constexpr size_t kFileLengthOffset    = 0x20;

/* Size of one icon-order array entry in the array buffer (tag + N×2-byte
   string IDs), as observed across all supported firmware versions. */
inline constexpr size_t kIconOrderSize         = 9;
/* Width of an object-table value slot (string ID, 2 bytes LE). */
inline constexpr size_t kObjectTableValueSize  = 2;
/* Exact byte length of the button body function that is rewritten. */
inline constexpr size_t kButtonBodySize        = 77;
/* Maximum UTF-16 units for the button title string. */
inline constexpr size_t kNavTitleMax           = 64;

/* ── Structures ────────────────────────────────────────────────────────── */

/* Parsed view of a Hermes HBC image; all offsets are into img.data[0..size). */
struct HermesImage {
  const unsigned char *data;
  size_t size;

  uint32_t functions;      /* number of function headers                  */
  uint32_t strings;        /* number of string table entries              */

  size_t function_headers; /* byte offset of the function-header array    */
  size_t string_table;     /* byte offset of the string table             */
  size_t overflow_table;   /* byte offset of the overflow string table    */
  size_t string_storage;   /* byte offset of raw string bytes             */
  size_t array_buffer;     /* byte offset of the array literal buffer     */
  size_t key_buffer;       /* byte offset of the key literal buffer       */
  size_t value_buffer;     /* byte offset of the value literal buffer     */
};

/* One decoded literal from a key/value buffer run. */
struct HermesLiteral {
  unsigned char kind;   /* literal kind tag (kLiteral*)  */
  size_t        offset; /* byte offset of the value data */
  size_t        width;  /* byte width of the value       */
  uint32_t      value;  /* up to 4 bytes, LE             */
};

/* Staged top-nav button title: donor string rewritten to hold the new label. */
struct NavTitle {
  uint32_t id;                        /* string-table ID of the donor entry */
  size_t   units;                     /* UTF-16 unit count of the new text  */
  size_t   text_at;                   /* byte offset in data[] of text body */
  size_t   entry_at;                  /* byte offset in data[] of ST entry  */
  unsigned char text[kNavTitleMax];       /* new text (UTF-16LE)            */
  unsigned char stock_text[kNavTitleMax]; /* original text bytes            */
  unsigned char entry[4];                 /* new string-table entry bytes   */
  unsigned char stock_entry[4];           /* original ST entry bytes        */
};

/* ── Helper inlines ────────────────────────────────────────────────────── */

inline bool range_contains(size_t total, size_t offset, size_t len) {
  return offset <= total && len <= total - offset;
}

inline uint16_t read_u16le(const unsigned char *p) {
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

inline uint32_t read_u32le(const unsigned char *p) {
  return static_cast<uint32_t>(p[0])        |
         static_cast<uint32_t>(p[1]) <<  8  |
         static_cast<uint32_t>(p[2]) << 16  |
         static_cast<uint32_t>(p[3]) << 24;
}

inline bool literal_is_string(unsigned char kind) {
  return kind >= kLiteralLongString && kind <= kLiteralByteString;
}

/* ── API ───────────────────────────────────────────────────────────────── */

/*
 * Open a Hermes HBC image: validate the header and derive all section offsets.
 * Returns false if the image is too small or the section layout is invalid.
 * data/size must remain valid for the lifetime of *img.
 */
bool hermes_open(const unsigned char *data, size_t size, HermesImage *img);

/*
 * Retrieve the byte offset and length of string <id> within img.data.
 * Handles both inline and overflow-table entries.
 */
bool hermes_string(const HermesImage &img, uint32_t id,
                   size_t *offset, size_t *length);

/*
 * Find the string-table ID of the first string whose bytes equal <text>.
 * Returns false if no such string exists.
 */
bool hermes_find_string(const HermesImage &img, std::string_view text,
                        uint32_t *id);

/*
 * Find the first zero-length string in the string table.
 * Used as a placeholder for the button title when no donor is available.
 */
bool hermes_empty_string(const HermesImage &img, uint32_t *id);

/*
 * Find a contiguous free window of <need> bytes inside the storage region
 * occupied by string <id>, where "free" means not shared by any other string.
 * On success *rel is the byte offset from img.string_storage.
 */
bool hermes_widest_window(const HermesImage &img, uint32_t id, size_t need,
                          size_t *rel);

/*
 * Build the 4 raw bytes that encode a string-table entry pointing to offset
 * <rel> from string_storage with length <len>, preserving the identifier bit.
 * Written into out[0..3].
 */
bool string_entry_bytes(const HermesImage &img, uint32_t id, size_t rel,
                        size_t len, unsigned char *out);

/*
 * Convert a UTF-8 string to UTF-16LE.  BMP only (no surrogates).
 * *units receives the number of 16-bit code units written.
 */
bool utf16_from_utf8(std::string_view text, unsigned char *out, size_t cap,
                     size_t *units);

/*
 * Find the function that contains bytecode address <addr>.
 * On success *offset is the byte offset of the function body in img.data,
 * and *size is its byte length.
 */
bool hermes_function_at(const HermesImage &img, size_t addr,
                        size_t *offset, size_t *size);

/*
 * Decode <want> consecutive literals from the key or value buffer starting at
 * absolute byte offset <base> + <start>.  Writes into out[0..want).
 */
bool hermes_literals(const HermesImage &img, size_t base, size_t start,
                     size_t want, HermesLiteral *out);

/*
 * Find the top-nav icon-order array in the array buffer that contains string
 * <sacrifice> (the entry that will be replaced by the LiteHEN slot).
 * *offset: byte offset of the array tag byte in img.data.
 * *slot:   byte offset of the sacrifice entry relative to *offset.
 */
bool hermes_find_nav_order(const HermesImage &img, uint32_t sacrifice,
                           size_t *offset, size_t *slot);

/*
 * Prepare the nav-title patch: find the donor string
 * ("AppInstUtilSetDefaultInstallStorageType"), locate a free window inside it
 * wide enough for the UTF-16LE title, and fill *out with the bytes to write.
 * The title text is taken from the LITEHEN_HOMEUI_NAV_TITLE compile-time macro.
 */
bool stage_nav_title(const HermesImage &img, NavTitle *out);

/*
 * Recompute the SHA-1 footer of the HBC file after patching.
 * file_length is the declared length from offset kFileLengthOffset.
 */
void reseal_hbc(unsigned char *data, size_t file_length);

} // namespace litehen::hermes
