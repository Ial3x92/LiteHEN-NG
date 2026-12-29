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

#include "hermes_image.hpp"
#include <string>

#include <sha1.hpp>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace litehen::hermes {

/* ── HBC header field offsets ──────────────────────────────────────────── */

static constexpr size_t kHeaderSize               = 128;
static constexpr size_t kFunctionCountOffset      = 0x28;
static constexpr size_t kStringKindCountOffset    = 0x2c;
static constexpr size_t kIdentifierCountOffset    = 0x30;
static constexpr size_t kStringCountOffset        = 0x34;
static constexpr size_t kOverflowCountOffset      = 0x38;
static constexpr size_t kStringStorageSizeOffset  = 0x3c;
static constexpr size_t kArrayBufferSizeOffset    = 0x50;
static constexpr size_t kKeyBufferSizeOffset      = 0x54;

/* ── Internal helpers ──────────────────────────────────────────────────── */

static size_t hbc_align(size_t v) {
  return (v + 3) & ~static_cast<size_t>(3);
}

/* Relative offset from string_storage for string <id>; *length set too. */
static bool hermes_string_span(const HermesImage &img, uint32_t id,
                               size_t *rel, size_t *length) {
  size_t offset = 0;
  if (!hermes_string(img, id, &offset, length))
    return false;
  *rel = offset - img.string_storage;
  return true;
}

/* ── Public API ────────────────────────────────────────────────────────── */

bool hermes_open(const unsigned char *data, size_t size, HermesImage *img) {
  if (size < kHeaderSize)
    return false;

  *img = {};
  img->data = data;
  img->size = size;
  img->functions = read_u32le(data + kFunctionCountOffset);
  img->strings   = read_u32le(data + kStringCountOffset);

  const uint32_t kinds       = read_u32le(data + kStringKindCountOffset);
  const uint32_t identifiers = read_u32le(data + kIdentifierCountOffset);
  const uint32_t overflow    = read_u32le(data + kOverflowCountOffset);
  const uint32_t storage     = read_u32le(data + kStringStorageSizeOffset);
  const uint32_t arrays      = read_u32le(data + kArrayBufferSizeOffset);
  const uint32_t keys        = read_u32le(data + kKeyBufferSizeOffset);

  if (!img->functions || !img->strings)
    return false;

  size_t at = hbc_align(kHeaderSize);

  img->function_headers = at;
  at = hbc_align(at + static_cast<size_t>(img->functions) * kFunctionHeaderSize);
  at = hbc_align(at + static_cast<size_t>(kinds) * 4);
  at = hbc_align(at + static_cast<size_t>(identifiers) * 4);
  img->string_table = at;

  at = hbc_align(at + static_cast<size_t>(img->strings) * 4);
  img->overflow_table = at;

  at = hbc_align(at + static_cast<size_t>(overflow) * 8);
  img->string_storage = at;

  at = hbc_align(at + storage);
  img->array_buffer = at;

  at = hbc_align(at + arrays);
  img->key_buffer = at;

  at = hbc_align(at + keys);
  img->value_buffer = at;

  return img->value_buffer <= size;
}

bool hermes_string(const HermesImage &img, uint32_t id,
                   size_t *offset, size_t *length) {
  if (id >= img.strings)
    return false;

  const size_t slot = img.string_table + static_cast<size_t>(id) * 4;
  if (slot + 4 > img.size)
    return false;

  const uint32_t packed = read_u32le(img.data + slot);
  size_t at  = (packed >> 1) & 0x7FFFFFu;
  size_t len = packed >> 24;

  if (packed & 1u)          /* identifier bit — still readable */
    return false;

  if (len == 0xFFu) {
    /* overflow entry */
    const size_t entry = img.overflow_table + at * 8;
    if (entry + 8 > img.size)
      return false;
    at  = read_u32le(img.data + entry);
    len = read_u32le(img.data + entry + 4);
  }

  *offset = img.string_storage + at;
  *length = len;
  return *offset + len <= img.size;
}

bool hermes_find_string(const HermesImage &img, std::string_view text,
                        uint32_t *id) {
  for (uint32_t i = 0; i < img.strings; ++i) {
    size_t offset = 0, length = 0;
    if (!hermes_string(img, i, &offset, &length) || length != text.size())
      continue;
    if (memcmp(img.data + offset, text.data(), length) == 0) {
      *id = i;
      return true;
    }
  }
  return false;
}

bool hermes_empty_string(const HermesImage &img, uint32_t *id) {
  for (uint32_t i = 0; i < img.strings; ++i) {
    size_t offset = 0, length = 0;
    if (hermes_string(img, i, &offset, &length) && length == 0) {
      *id = i;
      return true;
    }
  }
  return false;
}

bool hermes_widest_window(const HermesImage &img, uint32_t id, size_t need,
                          size_t *rel) {
  size_t own = 0, len = 0;
  if (!hermes_string_span(img, id, &own, &len) || len < need || len > 0xFFu)
    return false;

  /* Mark bytes blocked by other strings that overlap the same storage region */
  bool blocked[0x100] = {};

  for (uint32_t i = 0; i < img.strings; ++i) {
    if (i == id)
      continue;
    size_t other = 0, n = 0;
    if (!hermes_string_span(img, i, &other, &n) || !n)
      continue;
    if (other >= own + len || other + n <= own)
      continue;
    const size_t lo = other > own ? other - own : 0;
    const size_t hi = (other + n < own + len) ? (other + n - own) : len;
    for (size_t k = lo; k < hi && k < len; ++k)
      blocked[k] = true;
  }

  for (size_t start = 0; start + need <= len; ++start) {
    size_t k = 0;
    while (k < need && !blocked[start + k])
      ++k;
    if (k == need) {
      *rel = own + start;
      return true;
    }
  }
  return false;
}

bool string_entry_bytes(const HermesImage &img, uint32_t id, size_t rel,
                        size_t len, unsigned char *out) {
  if (rel >= (static_cast<size_t>(1) << kStringOffsetBits) || len > 0xFFu)
    return false;

  const uint32_t old =
      read_u32le(img.data + img.string_table + static_cast<size_t>(id) * 4);
  const uint32_t rebuilt = (old & 1u)
                         | (static_cast<uint32_t>(rel) << 1)
                         | (static_cast<uint32_t>(len) << 24);
  for (size_t i = 0; i < 4; ++i)
    out[i] = static_cast<unsigned char>(rebuilt >> (i * 8));
  return true;
}

bool utf16_from_utf8(std::string_view text, unsigned char *out, size_t cap,
                     size_t *units) {
  size_t n = 0;
  for (size_t at = 0; at < text.size();) {
    const unsigned char lead = static_cast<unsigned char>(text[at]);
    uint32_t point = lead;
    size_t extra = 0;

    if (lead >= 0xF0u)
      return false;   /* surrogates not supported */
    if (lead >= 0xE0u) { point = lead & 0x0Fu; extra = 2; }
    else if (lead >= 0xC0u) { point = lead & 0x1Fu; extra = 1; }
    else if (lead >= 0x80u) return false; /* unexpected continuation */

    if (at + extra >= text.size() || n * 2 + 2 > cap)
      return false;

    for (size_t k = 1; k <= extra; ++k) {
      const unsigned char tail = static_cast<unsigned char>(text[at + k]);
      if ((tail & 0xC0u) != 0x80u)
        return false;
      point = (point << 6) | (tail & 0x3Fu);
    }
    out[n * 2]     = static_cast<unsigned char>(point & 0xFFu);
    out[n * 2 + 1] = static_cast<unsigned char>(point >> 8);
    at += extra + 1;
    ++n;
  }
  *units = n;
  return true;
}

bool hermes_function_at(const HermesImage &img, size_t addr,
                        size_t *offset, size_t *size) {
  for (uint32_t i = 0; i < img.functions; ++i) {
    const size_t at =
        img.function_headers + static_cast<size_t>(i) * kFunctionHeaderSize;
    if (at + kFunctionHeaderSize > img.size)
      continue;

    const size_t start = read_u32le(img.data + at)     & 0x1FFFFFFu;
    const size_t len   = read_u32le(img.data + at + 4) & 0x7FFFu;

    if (start + len > img.size || addr < start || addr >= start + len)
      continue;

    *offset = start;
    *size   = len;
    return true;
  }
  return false;
}

bool hermes_literals(const HermesImage &img, size_t base, size_t start,
                     size_t want, HermesLiteral *out) {
  static constexpr size_t kWidths[8] = {0, 0, 0, 8, 4, 2, 1, 4};

  size_t at   = base + start;
  size_t done = 0;

  while (done < want) {
    if (at >= img.size)
      return false;

    const unsigned char tag = img.data[at++];
    size_t count = tag & 0x0Fu;

    if (tag & 0x80u) {
      if (at >= img.size)
        return false;
      count = (count << 8) | img.data[at++];
    }
    if (!count)
      return false;

    const unsigned char kind  = static_cast<unsigned char>((tag & 0x70u) >> 4);
    const size_t        width = kWidths[kind];

    for (size_t i = 0; i < count && done < want; ++i) {
      if (at + width > img.size)
        return false;

      HermesLiteral &slot = out[done++];
      slot = {kind, at, width, 0};
      for (size_t b = 0; b < width && b < 4; ++b)
        slot.value |= static_cast<uint32_t>(img.data[at + b]) << (b * 8);
      at += width;
    }
  }
  return true;
}

bool hermes_find_nav_order(const HermesImage &img, uint32_t sacrifice,
                           size_t *offset, size_t *slot) {
  static constexpr size_t kWidths[8] = {0, 0, 0, 8, 4, 2, 1, 4};

  size_t at = img.array_buffer;

  while (at < img.key_buffer) {
    const size_t   tag_at = at;
    const unsigned char tag   = img.data[at++];
    size_t count = tag & 0x0Fu;

    if (tag & 0x80u) {
      if (at >= img.key_buffer)
        return false;
      count = (count << 8) | img.data[at++];
    }

    const unsigned char kind  = static_cast<unsigned char>((tag & 0x70u) >> 4);
    const size_t        width = kWidths[kind];

    /* A run of short-string IDs whose total encoded size equals kIconOrderSize
       is the top-nav order array.  Look for the sacrifice entry inside it. */
    if (kind == kLiteralShortString &&
        count * width + (at - tag_at) == kIconOrderSize) {
      for (size_t i = 0; i < count; ++i) {
        if (at + i * 2 + 2 > img.size)
          break;
        if (read_u16le(img.data + at + i * 2) != sacrifice)
          continue;
        *offset = tag_at;
        *slot   = at + i * 2 - tag_at;
        return true;
      }
    }

    if (count)
      at += count * width;
  }
  return false;
}

/*
 * kNavTitleDonor: a string reliably present across all HomeUI firmware versions
 * whose storage region is wide enough to hold our title without touching other
 * strings.  "AppInstUtilSetDefaultInstallStorageType" (38 bytes) has been
 * stable since 9.00.
 */
static constexpr std::string_view kNavTitleDonor =
    "AppInstUtilSetDefaultInstallStorageType";

#ifndef LITEHEN_HOMEUI_NAV_TITLE
#define LITEHEN_HOMEUI_NAV_TITLE ""
#endif

bool stage_nav_title(const HermesImage &img, NavTitle *out) {
  static constexpr std::string_view kTitle = LITEHEN_HOMEUI_NAV_TITLE;

  if (!hermes_find_string(img, kNavTitleDonor, &out->id) || out->id > 0xFFFFu)
    return false;

  if (!utf16_from_utf8(kTitle, out->text, sizeof(out->text), &out->units) ||
      !out->units || out->units > 0xFFu)
    return false;

  size_t window = 0;
  if (!hermes_widest_window(img, out->id, out->units * 2, &window) ||
      window >= (static_cast<size_t>(1) << kStringOffsetBits))
    return false;

  out->text_at  = img.string_storage + window;
  out->entry_at = img.string_table + static_cast<size_t>(out->id) * 4;

  /* Build the new string-table entry (UTF-16 flag set, offset=window, len=units) */
  const uint32_t packed = 1u
      | (static_cast<uint32_t>(window)      << 1)
      | (static_cast<uint32_t>(out->units)  << 24);
  for (size_t i = 0; i < sizeof(out->entry); ++i)
    out->entry[i] = static_cast<unsigned char>(packed >> (i * 8));

  memcpy(out->stock_text,  img.data + out->text_at,  out->units * 2);
  memcpy(out->stock_entry, img.data + out->entry_at, sizeof(out->stock_entry));
  return true;
}

void reseal_hbc(unsigned char *data, size_t file_length) {
  if (file_length < kFooterSha1Size)
    return;

  const size_t body = file_length - kFooterSha1Size;

  SHA1_CTX ctx;
  SHA1Init(&ctx);
  SHA1Update(&ctx, data, static_cast<uint32_t>(body));

  unsigned char digest[kFooterSha1Size];
  SHA1Final(digest, &ctx);
  memcpy(data + body, digest, kFooterSha1Size);
}

} // namespace litehen::hermes
