/* Copyright (C) 2026 LiteHEN / LightningMods
 *
 * Parser for the <Patch><Metadata><PatchList> XML format used by
 * PS Patch / GoldHEN patch XML files.
 *
 * Each <Metadata> block becomes a cheat entry (toggle).
 * Each <Line Type="bytes" Address="0x..." Value="..."/> becomes a patch.
 * The XML does not carry original ("off") bytes; the applier reads them
 * from process memory before the first write so the patch can be toggled
 * back off.
 */

#include <litehen/log.h>
#include <cstdlib>
#include <memory>
#include <algorithm>
#include "cheats/i_cheat_parser.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "cheats/cheat_engine_internal.h"

namespace litehen::cheats {
namespace {

/* ── tiny XML helpers (no dependency on libxml) ────────────────────── */

/** Find the value of attribute `attr` inside a tag that starts with `<tag`.
 *  Searches forward from `start`.  Returns 0 on success, -1 on miss. */
int findAttr(const char *start, const char *tag, const char *attr,
             char *out, size_t out_size) {
  char marker[64];
  char attr_marker[64];
  std::snprintf(marker, sizeof(marker), "<%s", tag);
  std::snprintf(attr_marker, sizeof(attr_marker), "%s=\"", attr);

  const char *node = std::strstr(start, marker);
  if (!node) { out[0] = '\0'; return -1; }
  /* Stay inside this tag's opening element (up to the next '>') */
  const char *tag_end = std::strchr(node, '>');
  const char *val = std::strstr(node, attr_marker);
  if (!val || (tag_end && val > tag_end)) { out[0] = '\0'; return -1; }
  val += std::strlen(attr_marker);
  const char *end = std::strchr(val, '"');
  if (!end) { out[0] = '\0'; return -1; }
  size_t len = static_cast<size_t>(end - val);
  if (len >= out_size) len = out_size - 1;
  std::memcpy(out, val, len);
  out[len] = '\0';
  return 0;
}

/** Find the text content of <tag>TEXT</tag>.  Returns pointer past </tag>,
 *  or nullptr on miss. */
const char *findTagText(const char *start, const char *tag,
                        char *out, size_t out_size) {
  char open[64], close[64];
  std::snprintf(open, sizeof(open), "<%s>", tag);
  std::snprintf(close, sizeof(close), "</%s>", tag);
  const char *o = std::strstr(start, open);
  if (!o) { out[0] = '\0'; return nullptr; }
  o += std::strlen(open);
  const char *c = std::strstr(o, close);
  if (!c) { out[0] = '\0'; return nullptr; }
  size_t len = static_cast<size_t>(c - o);
  if (len >= out_size) len = out_size - 1;
  std::memcpy(out, o, len);
  out[len] = '\0';
  return c + std::strlen(close);
}

/* ── parser ────────────────────────────────────────────────────────── */

int parsePatchXml(const char *xml, litehen_cheat_file_t &out) {
  LOG_DEBUG("[engine] parse_patch_xml begin");
  litehen_cheat_file_clear(&out);

  /* <TitleID><ID>PPSAxxxxx</ID></TitleID> */
  char title_id[32] = {0};
  findTagText(xml, "ID", title_id, sizeof(title_id));
  if (title_id[0] == '\0') {
    LOG_ERROR("[engine] parse_patch_xml: missing <ID> in <TitleID>");
    return -1;
  }

  /* Walk every <Metadata ...> ... </Metadata> block.
   * The first one gives us the game title and default AppElf (process). */
  const char *cursor = xml;
  char game_title[128] = {0};
  char app_elf[128] = {0};
  bool first_metadata = true;

  while ((cursor = std::strstr(cursor, "<Metadata ")) != nullptr) {
    const char *meta_end = std::strstr(cursor, "</Metadata>");
    if (!meta_end) {
      LOG_WARN("[engine] parse_patch_xml: unclosed <Metadata>");
      break;
    }

    /* ── read Metadata attributes ── */
    char name[128] = {0};
    char note[256] = {0};
    char author[64] = {0};
    char app_ver[32] = {0};
    char elf[128] = {0};
    char title[128] = {0};

    findAttr(cursor, "Metadata", "Name", name, sizeof(name));
    findAttr(cursor, "Metadata", "Note", note, sizeof(note));
    findAttr(cursor, "Metadata", "Author", author, sizeof(author));
    findAttr(cursor, "Metadata", "AppVer", app_ver, sizeof(app_ver));
    findAttr(cursor, "Metadata", "AppElf", elf, sizeof(elf));
    findAttr(cursor, "Metadata", "Title", title, sizeof(title));

    if (name[0] == '\0') {
      LOG_WARN("[engine] parse_patch_xml: Metadata without Name, skipping");
      cursor = meta_end + 11;
      continue;
    }

    if (first_metadata) {
      /* Use the first block's Title / AppElf for the file-level fields. */
      std::snprintf(game_title, sizeof(game_title), "%s", title);
      std::snprintf(app_elf, sizeof(app_elf), "%s",
                    elf[0] != '\0' ? elf : "eboot.bin");
      std::snprintf(out.name, sizeof(out.name), "%s", game_title);
      std::snprintf(out.process, sizeof(out.process), "%s", app_elf);
      first_metadata = false;
    }

    /* Author(s) — may be comma-separated. */
    if (author[0] != '\0') {
      char *saveptr = nullptr;
      char author_copy[64];
      std::snprintf(author_copy, sizeof(author_copy), "%s", author);
      for (char *tok = strtok_r(author_copy, ",", &saveptr);
           tok != nullptr;
           tok = strtok_r(nullptr, ",", &saveptr)) {
        while (*tok == ' ') ++tok;  /* trim leading spaces */
        char *end = tok + std::strlen(tok) - 1;
        while (end > tok && *end == ' ') { *end = '\0'; --end; }
        litehen_cheat_file_add_author(&out, tok);
      }
    }

    /* ── allocate cheat entry ── */
    if (litehen_cheat_file_ensure_cheat(&out) != 0) {
      break;
    }
    litehen_cheat_entry_t *entry = &out.cheats[out.cheat_count];
    std::memset(entry, 0, sizeof(*entry));
    std::snprintf(entry->name, sizeof(entry->name), "%s", name);
    std::snprintf(entry->description, sizeof(entry->description), "%s", note);
    std::snprintf(entry->module_name, sizeof(entry->module_name), "%s",
                  elf[0] != '\0' ? elf : app_elf);

    /* ── walk <Line> elements inside <PatchList> ── */
    const char *line_cursor = std::strstr(cursor, "<PatchList>");
    if (!line_cursor || line_cursor > meta_end) {
      cursor = meta_end + 11;
      continue;
    }

    while ((line_cursor = std::strstr(line_cursor, "<Line ")) != nullptr &&
           line_cursor < meta_end) {
      char type[16] = {0};
      char address[32] = {0};
      char value[2200] = {0};  /* large enough for biggest patches */

      findAttr(line_cursor, "Line", "Type", type, sizeof(type));
      findAttr(line_cursor, "Line", "Address", address, sizeof(address));
      findAttr(line_cursor, "Line", "Value", value, sizeof(value));

      if (address[0] == '\0' || value[0] == '\0') {
        LOG_WARN("[engine] parse_patch_xml: Line missing Address/Value in '%s'",
                 name);
        line_cursor++;
        continue;
      }

      /* Only "bytes" type is supported. */
      if (type[0] != '\0' && std::strcmp(type, "bytes") != 0) {
        LOG_WARN("[engine] parse_patch_xml: unsupported Line Type='%s'", type);
        line_cursor++;
        continue;
      }

      /* Decode value hex string */
      size_t value_len = std::strlen(value) / 2;
      if (value_len == 0 || value_len > LITEHEN_MAX_PATCH_BYTES) {
        LOG_WARN("[engine] parse_patch_xml: patch too large (%zu bytes) in '%s',"
                 " skipping line", value_len, name);
        line_cursor++;
        continue;
      }

      if (litehen_cheat_entry_ensure_patch(entry) != 0) {
        LOG_ERROR("[engine] parse_patch_xml: ensure_patch failed");
        line_cursor++;
        continue;
      }

      litehen_patch_t *patch = &entry->patches[entry->patch_count];
      std::memset(patch, 0, sizeof(*patch));
      patch->offset = std::strtoull(address, nullptr, 16);
      patch->absolute = false;  /* offsets relative to eboot base */

      if (litehen_cheat_hex_decode(value, patch->on, sizeof(patch->on),
                                   &patch->on_len) == 0) {
        /* off[] left empty (off_len = 0); the applier will read the
         * original bytes from process memory before the first write. */
        entry->patch_count++;
      }

      line_cursor++;
    }

    if (entry->patch_count > 0) {
      LOG_TRACE("[engine] parse_patch_xml: '%s' patches=%zu", entry->name,
                entry->patch_count);
      out.cheat_count++;
    }
    cursor = meta_end + 11;
  }

  LOG_DEBUG("[engine] parse_patch_xml done cheats=%zu", out.cheat_count);
  return out.cheat_count > 0 ? 0 : -1;
}

} // namespace

class PatchXmlParser final : public ICheatParser {
public:
  const char *name() const override { return "xml"; }

  int parse(const uint8_t *data, size_t size,
            litehen_cheat_file_t &out) override {
    if (!data || size == 0) return -1;
    std::vector<char> buf(size + 1, '\0');
    std::memcpy(buf.data(), data, size);
    buf[size] = '\0';
    return parsePatchXml(buf.data(), out);
  }
};

std::unique_ptr<ICheatParser> makePatchXmlParser() {
  return std::make_unique<PatchXmlParser>();
}

} // namespace litehen::cheats
