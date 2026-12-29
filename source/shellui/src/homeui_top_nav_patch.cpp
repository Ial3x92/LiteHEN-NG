/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92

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
<http://www.gnu.org/licenses/>.  */

#include "homeui_top_nav_patch.hpp"

#if SHELLUI_HOMEUI_TOP_NAV_PATCH == 1

#include "defs.h"
#include "detour.h"
#include "external_symbols.hpp"
#include "hermes_image.hpp"
#include "hooked_funcs.hpp"
#include "ipc.hpp"

#include <stddef.h>
#include <stdint.h>
#include <string>
#include <string.h>

namespace {

constexpr unsigned char kHermesMagic[] = {0xc6, 0x1f, 0xbc, 0x03,
                                          0xc1, 0x03, 0x19, 0x1f};
constexpr unsigned char kLegacyRnpsBundleMagic[] = {0xe5, 0xd1, 0x0b, 0xfb};
constexpr unsigned char kPlainJsBundlePrefix[] = {
    '/', '*', '!', ' ', 'F', 'o', 'r', ' ', 'l', 'i', 'c', 'e', 'n', 's', 'e',
    ' ', 'i', 'n', 'f', 'o', 'r', 'm', 'a', 't', 'i', 'o', 'n'};
constexpr unsigned char kRnpsMagic[] = {'R', 'N', 'P', 'S',
                                        'H', 'E', 'D', 'R'};

constexpr size_t kRnpsPayloadOffsetField = 0x1c;
constexpr size_t kRnpsFallbackPayloadOffset = 0xb20;
constexpr const char *kLiteHenTopNavIconPath =
    "/system_ex/vsh_asset/litehen1.png";

static const unsigned char kLegacyOldIconOrder[] = {
    '[', '"', 'F', 'p', 's', '"', ',', '"', 'S', 'e', 'a', 'r', 'c', 'h',
    '"', ',', '"', 'S', 'e', 't', 't', 'i', 'n', 'g', 's', '"', ',', '"',
    'P', 'r', 'o', 'f', 'i', 'l', 'e', '"', ']'};
static const unsigned char kLegacyNewIconOrder[] = {
    '[', '"', 'S', 'e', 'a', 'r', 'c', 'h', '"', ',', '"', 'A', 'p', 'p',
    '"', ',', '"', 'S', 'e', 't', 't', 'i', 'n', 'g', 's', '"', ',', '"',
    'P', 'r', 'o', 'f', 'i', 'l', 'e', '"', ']'};
static const unsigned char kLegacyOldExportAlias[] = {
    't', '.', 'F', 'p', 's', '=', 'P'};
static const unsigned char kLegacyNewExportAlias[] = {
    't', '.', 'A', 'p', 'p', '=', 'h'};
static const char kLegacyOldAppErrorSource[] =
    "var h=(0,u().memo)((function(){var e=(0,m.default)().sendClientApplicationErrorEvent;return u().default.createElement(d.default,{iconId:\"download_error\",onPress:function(){var t=new Error(\"homeui ApplicationErrorEvent test\");e({errorMessage:t.message,stack:t.stack,severity:\"info\"})},title:\"Trigger AppError\",__source:{fileName:_,lineNumber:80}})}));t.ApplicationErrorEventTrigger=h;";
/* Module 231 forwards iconId directly to PUI Button.icon. */
static const char kLegacyNewAppErrorSourcePrefix[] =
    "var h=(0,u().memo)((function(){var e=(0,f.useInteractivePress)({link:\"LiteHEN?NavUI=01\"});return u().default.createElement(d.default,{iconId:{uri:\"/system_ex/vsh_asset/litehen1.png\"},onPress:e,title:\"\",__source:{fileName:_,lineNumber:80}})}));t.ApplicationErrorEventTrigger=h;";
/* 2.30/2.50 predate Fps/AppError system icons; reuse a debug-only Startup slot. */
static const unsigned char kLegacy2xOldIconOrder[] =
    "[\"StartupAnimation\",\"HiddenStartupAnimation\",\"Search\",\"Settings\",\"Profile\"]";
static const unsigned char kLegacy2xNewIconOrder[] =
    "[\"LiteHEN\",\"Search\",\"Settings\",\"Profile\"]"
    "                                  ";
static const unsigned char kLegacy2xOldExportAlias[] =
    "t.StartupAnimation=_;";
static const unsigned char kLegacy2xNewExportAlias[] =
    "t.LiteHEN=_        ; ";
static const char kLegacy2xOldButtonSource[] =
    "var _=(0,s().memo)((function(){var e=(0,s().useContext)(o().AppConfigContext).appConfig,t=(0,c.useInteractivePress)({action:\"click ani\",link:\"pshomeui:navigateToHome?intro=login\"});return e.isEnabled(\"showStartupButton\")?s().default.createElement(l.default,{iconId:\"trophy_rarity1_ultrarare\",onPress:function(){t()},title:\"Trigger Startup\",__source:{fileName:f,lineNumber:48}}):null}));";
static const char kLegacy2xNewButtonSourcePrefix[] =
    "var _=(0,s().memo)((function(){var e=(0,c.useInteractivePress)({link:\"LiteHEN?NavUI=01\"});return s().default.createElement(l.default,{iconId:{uri:\"/system_ex/vsh_asset/litehen1.png\"},onPress:e,title:\"\",__source:{fileName:f,lineNumber:48}})}));";
/* 3.00 through 3.21 use different minified identifiers than 4.x. */
static const unsigned char kLegacy3xOldExportAlias[] = {
    't', '.', 'F', 'p', 's', '=', 'S'};
static const unsigned char kLegacy3xNewExportAlias[] = {
    't', '.', 'A', 'p', 'p', '=', 'E'};
static const char kLegacy3xOldAppErrorSource[] =
    "var E=(0,s().memo)((function(){var e=(0,c.default)().sendClientApplicationErrorEvent;return s().default.createElement(f.default,{iconId:\"download_error\",onPress:function(){var t=new Error(\"homeui ApplicationErrorEvent test\");e({errorMessage:t.message,stack:t.stack,severity:\"info\"})},title:\"Trigger AppError\",__source:{fileName:d,lineNumber:77}})}));t.ApplicationErrorEventTrigger=E;";
static const char kLegacy3xNewAppErrorSourcePrefix[] =
    "var E=(0,s().memo)((function(){var e=(0,l.useInteractivePress)({link:\"LiteHEN?NavUI=01\"});return s().default.createElement(f.default,{iconId:{uri:\"/system_ex/vsh_asset/litehen1.png\"},onPress:e,title:\"\",__source:{fileName:d,lineNumber:77}})}));t.ApplicationErrorEventTrigger=E;";
/* 5.10 through 7.61 share this minified SystemIcon module shape. */
static const unsigned char kLegacy5x7xOldExportAlias[] = {
    't', '.', 'F', 'p', 's', '=', 'h'};
static const unsigned char kLegacy5x7xNewExportAlias[] = {
    't', '.', 'A', 'p', 'p', '=', 'b'};
static const char kLegacy5x7xOldAppErrorSource[] =
    "var b=(0,u().memo)((function(){var e=(0,f.default)().sendClientApplicationErrorEvent;return u().default.createElement(p.default,{iconId:\"download_error\",onPress:function(){var t=new Error(\"homeui ApplicationErrorEvent test\");e({errorMessage:t.message,stack:t.stack,severity:\"info\"})},title:\"Trigger AppError\",__source:{fileName:v,lineNumber:80,columnNumber:10}})}));t.ApplicationErrorEventTrigger=b;";
static const char kLegacy5x7xNewAppErrorSourcePrefix[] =
    "var b=(0,u().memo)((function(){var e=(0,c.useInteractivePress)({link:\"LiteHEN?NavUI=01\"});return u().default.createElement(p.default,{iconId:{uri:\"/system_ex/vsh_asset/litehen1.png\"},onPress:e,title:\"\",__source:{fileName:v,lineNumber:80,columnNumber:10}})}));t.ApplicationErrorEventTrigger=b;";

static const unsigned char kPlainJsOldExportAlias[] = {
    't', '.', 'F', 'p', 's', '=', 'I'};
static const unsigned char kPlainJsNewExportAlias[] = {
    't', '.', 'A', 'p', 'p', '=', 'b'};
static const char kPlainJsOldAppErrorSource[] =
    "var b=(0,a.memo)((function(){var e=(0,l.default)().sendClientApplicationErrorEvent;return(0,f.jsx)(m.default,{iconId:\"download_error\",onPress:function(){var t=new Error(\"homeui ApplicationErrorEvent test\");e({errorMessage:t.message,stack:t.stack,severity:\"info\"})},title:\"Trigger AppError\"})}));t.ApplicationErrorEventTrigger=b;";
static const char kPlainJsNewAppErrorSourcePrefix[] =
    "var b=(0,a.memo)((function(){var e=(0,d.useInteractivePress)({link:\"LiteHEN?NavUI=01\"});return(0,f.jsx)(m.default,{iconId:{uri:\"/system_ex/vsh_asset/litehen1.png\"},onPress:e,title:\"\"})}));t.ApplicationErrorEventTrigger=b;";

enum class SourceBundleKind {
  LegacyRnps,
  PlainJs,
};

struct SourcePatchStrategy {
  const unsigned char *old_export_alias;
  const unsigned char *new_export_alias;
  size_t export_alias_size;
  const char *old_app_error_source;
  const char *new_app_error_source_prefix;
  size_t source_block_size;
  size_t new_source_prefix_size;
};

struct SourceHomeUiOffsets {
  size_t title_id;
  size_t app_error_event_trigger;
  size_t navigate_to_home;
  size_t icon_order;
  size_t app_error_source;
  size_t export_alias;
};

struct SourceHomeUiProfile {
  const char *name;
  SourceBundleKind kind;
  size_t payload_size;
  SourceHomeUiOffsets offsets;
  const SourcePatchStrategy *strategy;
};

static const SourcePatchStrategy kLegacy2xSourceStrategy = {
    kLegacy2xOldExportAlias,
    kLegacy2xNewExportAlias,
    sizeof(kLegacy2xOldExportAlias) - 1,
    kLegacy2xOldButtonSource,
    kLegacy2xNewButtonSourcePrefix,
    sizeof(kLegacy2xOldButtonSource) - 1,
    sizeof(kLegacy2xNewButtonSourcePrefix) - 1,
};

static const SourcePatchStrategy kLegacy3xSourceStrategy = {
    kLegacy3xOldExportAlias,
    kLegacy3xNewExportAlias,
    sizeof(kLegacy3xOldExportAlias),
    kLegacy3xOldAppErrorSource,
    kLegacy3xNewAppErrorSourcePrefix,
    sizeof(kLegacy3xOldAppErrorSource) - 1,
    sizeof(kLegacy3xNewAppErrorSourcePrefix) - 1,
};

static const SourcePatchStrategy kLegacy4xSourceStrategy = {
    kLegacyOldExportAlias,
    kLegacyNewExportAlias,
    sizeof(kLegacyOldExportAlias),
    kLegacyOldAppErrorSource,
    kLegacyNewAppErrorSourcePrefix,
    sizeof(kLegacyOldAppErrorSource) - 1,
    sizeof(kLegacyNewAppErrorSourcePrefix) - 1,
};

static const SourcePatchStrategy kLegacy5x7xSourceStrategy = {
    kLegacy5x7xOldExportAlias,
    kLegacy5x7xNewExportAlias,
    sizeof(kLegacy5x7xOldExportAlias),
    kLegacy5x7xOldAppErrorSource,
    kLegacy5x7xNewAppErrorSourcePrefix,
    sizeof(kLegacy5x7xOldAppErrorSource) - 1,
    sizeof(kLegacy5x7xNewAppErrorSourcePrefix) - 1,
};

static const SourcePatchStrategy kPlainJsSourceStrategy = {
    kPlainJsOldExportAlias,
    kPlainJsNewExportAlias,
    sizeof(kPlainJsOldExportAlias),
    kPlainJsOldAppErrorSource,
    kPlainJsNewAppErrorSourcePrefix,
    sizeof(kPlainJsOldAppErrorSource) - 1,
    sizeof(kPlainJsNewAppErrorSourcePrefix) - 1,
};

/*
 * 2.x-7.x contain a pre-Hermes RNPS bundle. 8.x contains plain minified JS.
 * The patch operation is identical; only the bundle prefix and source shape
 * differ. Keep offsets together so adding a firmware is a single table edit.
 */
static const SourceHomeUiProfile kSourceHomeUiProfiles[] = {
    {
        /* name */ "2.30/2.50 NPXS40002 legacy HomeUI",
        /* kind */ SourceBundleKind::LegacyRnps,
        /* payload_size */ 0x1631e0,
        /* offsets */ {
            /* title_id */ 0x157069,
            /* app_error_event_trigger */ 0x0,
            /* navigate_to_home */ 0x4b8b4,
            /* icon_order */ 0xc0a75,
            /* app_error_source */ 0x11261c,
            /* export_alias */ 0x11279e,
        },
        /* strategy */ &kLegacy2xSourceStrategy,
    },
    {
        /* name */ "3.00/3.10/3.20/3.21 NPXS40002 legacy HomeUI",
        /* kind */ SourceBundleKind::LegacyRnps,
        /* payload_size */ 0x150130,
        /* offsets */ {
            /* title_id */ 0x6b460,
            /* app_error_event_trigger */ 0xa7fbb,
            /* navigate_to_home */ 0x3ce58,
            /* icon_order */ 0xa7ef4,
            /* app_error_source */ 0x102baf,
            /* export_alias */ 0x102e83,
        },
        /* strategy */ &kLegacy3xSourceStrategy,
    },
    {
        /* name */ "4.00/4.02/4.03/4.50/4.51 NPXS40002 legacy HomeUI",
        /* kind */ SourceBundleKind::LegacyRnps,
        /* payload_size */ 0x152990,
        /* offsets */ {
            /* title_id */ 0x6ae31,
            /* app_error_event_trigger */ 0xa6bb1,
            /* navigate_to_home */ 0x40386,
            /* icon_order */ 0xa6aea,
            /* app_error_source */ 0x1021c9,
            /* export_alias */ 0x10249d,
        },
        /* strategy */ &kLegacy4xSourceStrategy,
    },
    {
        /* name */ "5.00/5.02 NPXS40002 legacy HomeUI",
        /* kind */ SourceBundleKind::LegacyRnps,
        /* payload_size */ 0x17a690,
        /* offsets */ {
            /* title_id */ 0x6b123,
            /* app_error_event_trigger */ 0xae18e,
            /* navigate_to_home */ 0x3b28b,
            /* icon_order */ 0xae0c7,
            /* app_error_source */ 0x119be8,
            /* export_alias */ 0x119edc,
        },
        /* strategy */ &kLegacy5x7xSourceStrategy,
    },
    {
        /* name */ "5.10/5.50 NPXS40002 legacy HomeUI",
        /* kind */ SourceBundleKind::LegacyRnps,
        /* payload_size */ 0x185c30,
        /* offsets */ {
            /* title_id */ 0x6e217,
            /* app_error_event_trigger */ 0xb12de,
            /* navigate_to_home */ 0x3da05,
            /* icon_order */ 0xb1217,
            /* app_error_source */ 0x124d28,
            /* export_alias */ 0x12501c,
        },
        /* strategy */ &kLegacy5x7xSourceStrategy,
    },
    {
        /* name */ "6.00/6.02 NPXS40002 legacy HomeUI",
        /* kind */ SourceBundleKind::LegacyRnps,
        /* payload_size */ 0x185d00,
        /* offsets */ {
            /* title_id */ 0x6c51d,
            /* app_error_event_trigger */ 0xaece9,
            /* navigate_to_home */ 0x385a9,
            /* icon_order */ 0xaec22,
            /* app_error_source */ 0x11ec20,
            /* export_alias */ 0x11ef14,
        },
        /* strategy */ &kLegacy5x7xSourceStrategy,
    },
    {
        /* name */ "7.40/7.61 NPXS40002 legacy HomeUI",
        /* kind */ SourceBundleKind::LegacyRnps,
        /* payload_size */ 0x19dc10,
        /* offsets */ {
            /* title_id */ 0x75314,
            /* app_error_event_trigger */ 0xbf1a4,
            /* navigate_to_home */ 0x3d8ed,
            /* icon_order */ 0xbf0dd,
            /* app_error_source */ 0x135ed5,
            /* export_alias */ 0x1361c9,
        },
        /* strategy */ &kLegacy5x7xSourceStrategy,
    },
    {
        /* name */ "8.00/8.40 NPXS40002 plain-JS HomeUI",
        /* kind */ SourceBundleKind::PlainJs,
        /* payload_size */ 0x158070,
        /* offsets */ {
            /* title_id */ 0x5a8b3,
            /* app_error_event_trigger */ 0x9e910,
            /* navigate_to_home */ 0x325d1,
            /* icon_order */ 0x9e84b,
            /* app_error_source */ 0x100183,
            /* export_alias */ 0x1003e4,
        },
        /* strategy */ &kPlainJsSourceStrategy,
    },
};

static_assert(sizeof(kLegacyOldIconOrder) == sizeof(kLegacyNewIconOrder));
static_assert(sizeof(kLegacy2xOldIconOrder) ==
              sizeof(kLegacy2xNewIconOrder));
static_assert(sizeof(kLegacy2xOldExportAlias) ==
              sizeof(kLegacy2xNewExportAlias));
static_assert(sizeof(kLegacy3xOldExportAlias) ==
              sizeof(kLegacy3xNewExportAlias));
static_assert(sizeof(kLegacyOldExportAlias) == sizeof(kLegacyNewExportAlias));
static_assert(sizeof(kLegacy5x7xOldExportAlias) ==
              sizeof(kLegacy5x7xNewExportAlias));
static_assert(sizeof(kPlainJsOldExportAlias) ==
              sizeof(kPlainJsNewExportAlias));
static_assert(sizeof(kLegacyNewAppErrorSourcePrefix) <=
              sizeof(kLegacyOldAppErrorSource));
static_assert(sizeof(kLegacy2xNewButtonSourcePrefix) <=
              sizeof(kLegacy2xOldButtonSource));
static_assert(sizeof(kLegacy3xNewAppErrorSourcePrefix) <=
              sizeof(kLegacy3xOldAppErrorSource));
static_assert(sizeof(kLegacy5x7xNewAppErrorSourcePrefix) <=
              sizeof(kLegacy5x7xOldAppErrorSource));
static_assert(sizeof(kPlainJsNewAppErrorSourcePrefix) <=
              sizeof(kPlainJsOldAppErrorSource));

void (*g_react_button_set_icon_source_orig)(MonoObject *instance,
                                            MonoObject *source) = nullptr;
void (*g_react_button_set_inverted_icon_source)(MonoObject *instance,
                                                MonoObject *source) = nullptr;

struct HbcView {
  unsigned char *data;
  size_t size;
  size_t base_offset;
};

struct SourceBundleView {
  unsigned char *data;
  size_t size;
  size_t base_offset;
};

struct SourceBundleFormat {
  SourceBundleKind kind;
  const unsigned char *prefix;
  size_t prefix_size;
};

static const SourceBundleFormat kSourceBundleFormats[] = {
    {SourceBundleKind::LegacyRnps, kLegacyRnpsBundleMagic,
     sizeof(kLegacyRnpsBundleMagic)},
    {SourceBundleKind::PlainJs, kPlainJsBundlePrefix,
     sizeof(kPlainJsBundlePrefix)},
};

struct BytePatch {
  const char *name;
  size_t offset;
  const unsigned char *expected;
  const unsigned char *alternate_expected;
  const unsigned char *second_alternate_expected;
  const unsigned char *replacement;
  size_t size;
};


static bool range_contains(size_t size, size_t offset, size_t len) {
  return offset <= size && len <= size - offset;
}

static bool bytes_equal(const unsigned char *lhs, const unsigned char *rhs,
                        size_t len) {
  return memcmp(lhs, rhs, len) == 0;
}

static uint32_t read_u32le(const unsigned char *p) {
  return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) |
         ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool has_magic(const unsigned char *data, size_t size,
                      const unsigned char *magic, size_t magic_size) {
  return range_contains(size, 0, magic_size) &&
         bytes_equal(data, magic, magic_size);
}

static bool hbc_at(unsigned char *buffer, size_t available, size_t offset,
                   HbcView *out) {
  if (!range_contains(available, offset, sizeof(kHermesMagic)) ||
      !has_magic(buffer + offset, available - offset, kHermesMagic,
                 sizeof(kHermesMagic))) {
    return false;
  }

  out->data = buffer + offset;
  out->size = available - offset;
  out->base_offset = offset;
  return true;
}

static bool locate_hbc(unsigned char *buffer, size_t visible_size,
                       size_t capacity, HbcView *out) {
  const size_t available = capacity > visible_size ? capacity : visible_size;

  if (hbc_at(buffer, available, 0, out)) {
    return true;
  }

  if (!has_magic(buffer, available, kRnpsMagic, sizeof(kRnpsMagic))) {
    return false;
  }

  size_t rnps_payload_offset = kRnpsFallbackPayloadOffset;
  if (range_contains(available, kRnpsPayloadOffsetField, sizeof(uint32_t))) {
    const uint32_t declared_offset =
        read_u32le(buffer + kRnpsPayloadOffsetField);
    if (declared_offset > 0 && declared_offset < available) {
      rnps_payload_offset = declared_offset;
    }
  }

  if (hbc_at(buffer, available, rnps_payload_offset, out)) {
    return true;
  }

  if (rnps_payload_offset != kRnpsFallbackPayloadOffset &&
      hbc_at(buffer, available, kRnpsFallbackPayloadOffset, out)) {
    return true;
  }

  return false;
}

static bool source_bundle_at(unsigned char *buffer, size_t available,
                             size_t offset, const SourceBundleFormat &format,
                             SourceBundleView *out) {
  if (!range_contains(available, offset, format.prefix_size) ||
      !has_magic(buffer + offset, available - offset, format.prefix,
                 format.prefix_size)) {
    return false;
  }

  out->data = buffer + offset;
  out->size = available - offset;
  out->base_offset = offset;
  return true;
}

static bool locate_source_bundle(unsigned char *buffer, size_t visible_size,
                                 size_t capacity,
                                 const SourceBundleFormat &format,
                                 SourceBundleView *out) {
  const size_t available = capacity > visible_size ? capacity : visible_size;
  if (source_bundle_at(buffer, available, 0, format, out)) {
    return true;
  }
  if (!has_magic(buffer, available, kRnpsMagic, sizeof(kRnpsMagic))) {
    return false;
  }

  size_t payload_offset = kRnpsFallbackPayloadOffset;
  if (range_contains(available, kRnpsPayloadOffsetField, sizeof(uint32_t))) {
    const uint32_t declared_offset =
        read_u32le(buffer + kRnpsPayloadOffsetField);
    if (declared_offset > 0 && declared_offset < available) {
      payload_offset = declared_offset;
    }
  }

  if (source_bundle_at(buffer, available, payload_offset, format, out)) {
    return true;
  }
  return payload_offset != kRnpsFallbackPayloadOffset &&
         source_bundle_at(buffer, available, kRnpsFallbackPayloadOffset, format,
                          out);
}

static bool source_bytes_at(const SourceBundleView &bundle, size_t offset,
                            const unsigned char *expected, size_t len) {
  return range_contains(bundle.size, offset, len) &&
         bytes_equal(bundle.data + offset, expected, len);
}

static bool source_is_target(const SourceBundleView &bundle,
                             const SourceHomeUiProfile &profile) {
  const SourcePatchStrategy &strategy = *profile.strategy;
  const size_t source_offset = profile.offsets.app_error_source;
  if (!range_contains(bundle.size, source_offset,
                      strategy.source_block_size) ||
      !source_bytes_at(
          bundle, source_offset,
          reinterpret_cast<const unsigned char *>(
              strategy.new_app_error_source_prefix),
          strategy.new_source_prefix_size)) {
    return false;
  }

  const unsigned char *source = bundle.data + source_offset;
  for (size_t i = strategy.new_source_prefix_size;
       i < strategy.source_block_size; ++i) {
    if (source[i] != ' ') {
      return false;
    }
  }
  return true;
}

static bool validate_source(const SourceBundleView &bundle,
                            const SourceHomeUiProfile &profile,
                            bool *already_applied) {
  const SourcePatchStrategy &strategy = *profile.strategy;
  const size_t source_offset = profile.offsets.app_error_source;
  if (!range_contains(bundle.size, source_offset,
                      strategy.source_block_size)) {
#if SHELL_DEBUG == 1
    LOG_DEBUG("homeui_top_nav_patch: source AppError block out of range");
#endif
    return false;
  }

  if (source_is_target(bundle, profile)) {
    *already_applied = true;
    return true;
  }

  if (!source_bytes_at(
          bundle, source_offset,
          reinterpret_cast<const unsigned char *>(strategy.old_app_error_source),
          strategy.source_block_size)) {
#if SHELL_DEBUG == 1
    LOG_WARN("homeui_top_nav_patch: source AppError mismatch for '%s'; "
             "skip",
             profile.name);
#endif
    return false;
  }

  *already_applied = false;
  return true;
}

static void apply_source(const SourceBundleView &bundle,
                         const SourceHomeUiProfile &profile) {
  const SourcePatchStrategy &strategy = *profile.strategy;
  unsigned char *target = bundle.data + profile.offsets.app_error_source;
  memcpy(target, strategy.new_app_error_source_prefix,
         strategy.new_source_prefix_size);
  memset(target + strategy.new_source_prefix_size, ' ',
         strategy.source_block_size - strategy.new_source_prefix_size);
}

static bool validate_patch(const SourceBundleView &bundle,
                           const BytePatch &patch, bool *already_applied) {
  if (!range_contains(bundle.size, patch.offset, patch.size)) {
#if SHELL_DEBUG == 1
    LOG_DEBUG("homeui_top_nav_patch: source %s out of range at payload+0x%llx",
              patch.name, (unsigned long long)patch.offset);
#endif
    return false;
  }

  const unsigned char *current = bundle.data + patch.offset;
  if (bytes_equal(current, patch.replacement, patch.size)) {
    *already_applied = true;
    return true;
  }

  if (bytes_equal(current, patch.expected, patch.size) ||
      (patch.alternate_expected &&
       bytes_equal(current, patch.alternate_expected, patch.size)) ||
      (patch.second_alternate_expected &&
       bytes_equal(current, patch.second_alternate_expected, patch.size))) {
    *already_applied = false;
    return true;
  }

#if SHELL_DEBUG == 1
  LOG_WARN("homeui_top_nav_patch: source %s mismatch at payload+0x%llx; skip",
           patch.name, (unsigned long long)patch.offset);
#endif
  return false;
}

static void apply_patch(const SourceBundleView &bundle,
                        const BytePatch &patch) {
  const unsigned char *current = bundle.data + patch.offset;
  if (!bytes_equal(current, patch.replacement, patch.size)) {
    memcpy(bundle.data + patch.offset, patch.replacement, patch.size);
  }
}

/*
 * Focused top-nav buttons use invertedIconSource. Named system icons (Search,
 * Settings) resolve both states from iconId; a custom file URI only fills the
 * normal source unless we mirror it into invertedIcon.
 *
 * Crash history was from Fps body hijack on game-close remount, not from this
 * mirror itself. Still harden: path filter, exception-safe ToString, re-entry
 * guard (SetinvertedIconSource must not re-enter SetIconSource).
 */
static bool is_homeui_top_nav_icon_source(MonoObject *source) {
  if (!source || !mono_object_to_string) {
    return false;
  }

  MonoObject *exception = nullptr;
  MonoString *text = mono_object_to_string(source, &exception);
  if (exception || !text) {
    return false;
  }

  return Mono_to_String(text).find(kLiteHenTopNavIconPath) !=
         std::string::npos;
}

static void ReactButtonShadowNode_SetIconSource_Hook(MonoObject *instance,
                                                     MonoObject *source) {
  thread_local int depth = 0;

  if (g_react_button_set_icon_source_orig) {
    g_react_button_set_icon_source_orig(instance, source);
  }

  if (depth > 0 || !shellui_hooks_are_ready() || !instance || !source ||
      !g_react_button_set_inverted_icon_source ||
      !is_homeui_top_nav_icon_source(source)) {
    return;
  }

  ++depth;
  g_react_button_set_inverted_icon_source(instance, source);
  --depth;
#if SHELL_DEBUG == 1
  LOG_DEBUG("homeui_top_nav_patch: mirrored LiteHEN icon to invertedIcon");
#endif
}

static const SourceHomeUiProfile *
find_source_homeui_profile(const SourceBundleView &bundle,
                           SourceBundleKind kind) {
  for (const SourceHomeUiProfile &profile : kSourceHomeUiProfiles) {
    const SourceHomeUiOffsets &offsets = profile.offsets;
    if (profile.kind != kind || bundle.size != profile.payload_size ||
        !source_bytes_at(
            bundle, offsets.title_id,
            reinterpret_cast<const unsigned char *>("NPXS40002"),
            sizeof("NPXS40002") - 1) ||
        (offsets.app_error_event_trigger != 0 &&
         !source_bytes_at(
             bundle, offsets.app_error_event_trigger,
             reinterpret_cast<const unsigned char *>(
                 "ApplicationErrorEventTrigger"),
             sizeof("ApplicationErrorEventTrigger") - 1)) ||
        !source_bytes_at(
            bundle, offsets.navigate_to_home,
            reinterpret_cast<const unsigned char *>("pshomeui:navigateToHome"),
            sizeof("pshomeui:navigateToHome") - 1)) {
      continue;
    }
    return &profile;
  }
  return nullptr;
}

static bool patch_source_homeui_top_nav(const SourceBundleView &bundle,
                                        SourceBundleKind kind) {
  const SourceHomeUiProfile *profile =
      find_source_homeui_profile(bundle, kind);
  if (!profile) {
#if SHELL_DEBUG == 1
    LOG_WARN("homeui_top_nav_patch: skip unknown source HomeUI");
#endif
    return false;
  }

  const SourcePatchStrategy &strategy = *profile->strategy;
  const bool uses_legacy2x_layout =
      profile->strategy == &kLegacy2xSourceStrategy;
  const unsigned char *old_icon_order =
      uses_legacy2x_layout ? kLegacy2xOldIconOrder : kLegacyOldIconOrder;
  const unsigned char *new_icon_order =
      uses_legacy2x_layout ? kLegacy2xNewIconOrder : kLegacyNewIconOrder;
  const size_t icon_order_size =
      uses_legacy2x_layout ? sizeof(kLegacy2xOldIconOrder) - 1
                           : sizeof(kLegacyOldIconOrder);
  const BytePatch patches[] = {
      {"source home icon order", profile->offsets.icon_order,
       old_icon_order, nullptr, nullptr, new_icon_order, icon_order_size},
      {"source App export alias", profile->offsets.export_alias,
       strategy.old_export_alias, nullptr, nullptr, strategy.new_export_alias,
       strategy.export_alias_size},
  };

  bool source_already_applied = false;
  if (!validate_source(bundle, *profile, &source_already_applied)) {
    return false;
  }

  bool any_change = !source_already_applied;
  for (const BytePatch &patch : patches) {
    bool already_applied = false;
    if (!validate_patch(bundle, patch, &already_applied)) {
      return false;
    }
    any_change = any_change || !already_applied;
  }

  if (!any_change) {
#if SHELL_DEBUG == 1
    LOG_WARN("homeui_top_nav_patch: source HomeUI already applied "
             "(rnps_base=0x%llx)",
             (unsigned long long)bundle.base_offset);
#endif
    return true;
  }

  for (const BytePatch &patch : patches) {
    apply_patch(bundle, patch);
  }
  apply_source(bundle, *profile);

#if SHELL_DEBUG == 1
  LOG_DEBUG("homeui_top_nav_patch: activated '%s' (rnps_base=0x%llx)",
            profile->name, (unsigned long long)bundle.base_offset);
#endif
  return true;
}

/* ── Semantic HBC patch (firmware-agnostic, firmware 9.00+) ─────────────── */

/*
 * Shape of the ApplicationErrorEventTrigger button function body (77 bytes).
 * Fields are register/string indices extracted at their bytecode positions.
 */
struct NavBodyShape {
  uint8_t  jsx_slot;
  uint8_t  jsx_string;
  uint8_t  component_slot;
  uint8_t  default_string;
  uint16_t size_hint;
  uint16_t literal_count;
  uint16_t key_index;
  uint16_t value_index;
  uint16_t press_string;
};

/*
 * Verify that the 77-byte function at img.data+body matches the opcode shape
 * of a useInteractivePress button factory and extract its shape fields.
 */
static bool read_nav_body(const litehen::hermes::HermesImage &img, size_t body,
                          uint32_t sender, NavBodyShape *shape) {
  using namespace litehen::hermes;
  struct Expect { size_t at; unsigned char op; };

  static constexpr Expect kShape[] = {
      {0x00, kOpCreateEnvironment},
      {0x02, kOpGetEnvironment},
      {0x05, kOpLoadFromEnvironment},
      {0x09, kOpGetByIdShort},
      {0x0e, kOpLoadConstUndefined},
      {0x10, kOpCall1},
      {0x14, kOpGetById},
      {0x1a, kOpStoreToEnvironment},
      {0x1e, kOpLoadFromEnvironment},
      {0x22, kOpGetByIdShort},
      {0x27, kOpLoadFromEnvironment},
      {0x2b, kOpGetByIdShort},
      {0x30, kOpNewObjectWithBuffer},
      {0x3a, kOpCreateClosure},
      {0x3f, kOpPutById},
      {0x45, kOpCall3},
      {0x4b, kOpRet},
  };

  for (const Expect &want : kShape)
    if (img.data[body + want.at] != want.op)
      return false;

  if (read_u16le(img.data + body + 0x18) != sender)
    return false;

  shape->jsx_slot       = img.data[body + 0x21];
  shape->jsx_string     = img.data[body + 0x26];
  shape->component_slot = img.data[body + 0x2a];
  shape->default_string = img.data[body + 0x2f];
  shape->size_hint      = read_u16le(img.data + body + 0x32);
  shape->literal_count  = read_u16le(img.data + body + 0x34);
  shape->key_index      = read_u16le(img.data + body + 0x36);
  shape->value_index    = read_u16le(img.data + body + 0x38);
  shape->press_string   = read_u16le(img.data + body + 0x43);

  return true;
}

/*
 * Find the environment slot that holds the useInteractivePress hook.
 * Scans for a LoadFromEnvironment/GetById pair that references <hook>.
 */
static bool find_nav_press_slot(const litehen::hermes::HermesImage &img,
                                uint32_t hook, uint8_t *slot) {
  using namespace litehen::hermes;
  for (size_t at = 0; at + 10 <= img.size; ++at) {
    if (img.data[at] != kOpLoadFromEnvironment ||
        img.data[at + 4] != kOpGetById)
      continue;
    if (img.data[at + 6] != img.data[at + 1])
      continue;
    if (read_u16le(img.data + at + 8) != hook)
      continue;
    *slot = img.data[at + 3];
    return true;
  }
  return false;
}

/* Minimal sequential byte writer used by derive_nav_body. */
struct HbcWriter {
  unsigned char *data;
  size_t         size;
  size_t         at;

  void u8(unsigned v) {
    if (at < size)
      data[at++] = static_cast<unsigned char>(v);
  }
  void u16(unsigned v) { u8(v & 0xFF); u8((v >> 8) & 0xFF); }
};

/*
 * Build a 77-byte useInteractivePress button body from the shape extracted by
 * read_nav_body, the press slot from find_nav_press_slot, and the string IDs
 * for hook/link_uri/link_prop.  Returns false if the layout overflows.
 */
static bool derive_nav_body(const NavBodyShape &shape, uint8_t press_slot,
                            uint32_t hook, uint32_t link_uri,
                            uint32_t link_prop, unsigned char *out) {
  using namespace litehen::hermes;
  HbcWriter w = {out, kButtonBodySize, 0};

  w.u8(kOpGetEnvironment);    w.u8(0);             w.u8(0);
  w.u8(kOpLoadFromEnvironment); w.u8(1);           w.u8(0); w.u8(press_slot);
  w.u8(kOpGetById);           w.u8(4);             w.u8(1); w.u8(3); w.u16(hook);
  w.u8(kOpNewObject);         w.u8(1);
  w.u8(kOpLoadConstString);   w.u8(2);             w.u16(link_uri);
  w.u8(kOpPutNewOwnById);     w.u8(1);             w.u8(2); w.u16(link_prop);
  w.u8(kOpLoadConstUndefined); w.u8(3);
  w.u8(kOpCall2);             w.u8(5);             w.u8(4); w.u8(3); w.u8(1);
  w.u8(kOpLoadFromEnvironment); w.u8(1);           w.u8(0); w.u8(shape.jsx_slot);
  w.u8(kOpGetByIdShort);      w.u8(2);             w.u8(1); w.u8(2); w.u8(shape.jsx_string);
  w.u8(kOpLoadFromEnvironment); w.u8(1);           w.u8(0); w.u8(shape.component_slot);
  w.u8(kOpGetByIdShort);      w.u8(1);             w.u8(1); w.u8(1); w.u8(shape.default_string);
  w.u8(kOpNewObjectWithBuffer); w.u8(0);
    w.u16(shape.size_hint); w.u16(shape.literal_count);
    w.u16(shape.key_index); w.u16(shape.value_index);
  w.u8(kOpPutById);           w.u8(0);             w.u8(5); w.u8(1); w.u16(shape.press_string);
  w.u8(kOpCall3);             w.u8(0);             w.u8(2); w.u8(3); w.u8(1); w.u8(0);
  w.u8(kOpRet);               w.u8(0);

  if (w.at > kButtonBodySize || (kButtonBodySize - w.at) % 2)
    return false;

  while (w.at < kButtonBodySize) { w.u8(kOpRet); w.u8(0); }
  return true;
}

/* Anchor strings: stable across all firmware versions. */
static constexpr std::string_view kNavErrorSender =
    "sendClientApplicationErrorEvent";
static constexpr std::string_view kNavEntryName =
    "ApplicationErrorEventTrigger";
static constexpr std::string_view kNavPressHook    = "useInteractivePress";
static constexpr std::string_view kNavLinkProp     = "link";
static constexpr std::string_view kNavIconProp     = "iconId";
static constexpr std::string_view kNavTitleProp    = "title";
static constexpr std::string_view kNavSacrificeEntry = "Fps";
static constexpr std::string_view kStockNavLinkUri = "Trigger AppError";
static constexpr std::string_view kStockNavIconUri =
    "homeui ApplicationErrorEvent test";
static constexpr std::string_view kNewNavLinkUri   = "LiteHEN?NavUI=01";
static constexpr std::string_view kNewNavIconUri   =
    "/system_ex/vsh_asset/litehen1.png";
static_assert(kNewNavLinkUri.size() == kStockNavLinkUri.size(),
              "link URI replacement must be exactly 16 bytes");
static_assert(kNewNavIconUri.size() == kStockNavIconUri.size(),
              "icon URI replacement must be exactly 33 bytes");

/*
 * Firmware-agnostic semantic patch of the HomeUI Hermes HBC (firmware 9.00+).
 *
 * Derives all offsets from the HBC header at runtime; does not require the
 * homeui_top_nav_profiles.inc table.  Calls reseal_hbc on success.
 */
static bool patch_hbc_homeui_top_nav(HbcView &hbc) {
  using namespace litehen::hermes;

  HermesImage img = {};
  if (!hermes_open(hbc.data, hbc.size, &img)) {
#if SHELL_DEBUG == 1
    LOG_WARN("homeui_top_nav_patch: hermes_open failed "
             "(hbc_base=0x%llx)", (unsigned long long)hbc.base_offset);
#endif
    return false;
  }

  /* ── 1. Locate anchor strings ───────────────────────────────────────── */
  uint32_t sender = 0, entry = 0, hook = 0, link_prop = 0, empty = 0;
  uint32_t link_uri = 0, icon_uri = 0, sacrifice = 0;

  if (!hermes_find_string(img, kNavErrorSender,    &sender)   ||
      !hermes_find_string(img, kNavEntryName,      &entry)    ||
      !hermes_find_string(img, kNavPressHook,      &hook)     ||
      !hermes_find_string(img, kNavLinkProp,       &link_prop)||
      !hermes_find_string(img, kStockNavLinkUri,   &link_uri) ||
      !hermes_find_string(img, kStockNavIconUri,   &icon_uri) ||
      !hermes_find_string(img, kNavSacrificeEntry, &sacrifice)||
      !hermes_empty_string(img, &empty)) {
#if SHELL_DEBUG == 1
    LOG_WARN("homeui_top_nav_patch: anchor strings missing; leaving stock "
             "(hbc_base=0x%llx)", (unsigned long long)hbc.base_offset);
#endif
    return false;
  }

  /* ── 2. Verify string slot sizes ────────────────────────────────────── */
  size_t link_at = 0, link_len = 0, icon_at = 0, icon_len = 0;
  if (!hermes_string(img, link_uri, &link_at, &link_len) ||
      !hermes_string(img, icon_uri, &icon_at, &icon_len) ||
      link_len != kNewNavLinkUri.size() ||
      icon_len != kNewNavIconUri.size()) {
#if SHELL_DEBUG == 1
    LOG_WARN("homeui_top_nav_patch: string slot size mismatch "
             "(link=%zu/%zu icon=%zu/%zu); leaving stock",
             link_len, kNewNavLinkUri.size(),
             icon_len, kNewNavIconUri.size());
#endif
    return false;
  }

  /* ── 3. Find ApplicationErrorEventTrigger button body ───────────────── */
  size_t body = 0;
  NavBodyShape shape = {};
  bool located = false;

  for (size_t at = 0; at + 6 <= img.size && !located; ++at) {
    if (img.data[at] != kOpGetById || read_u16le(img.data + at + 4) != sender)
      continue;
    size_t start = 0, len = 0;
    if (!hermes_function_at(img, at, &start, &len) || len != kButtonBodySize)
      continue;
    if (!read_nav_body(img, start, sender, &shape))
      continue;
    body  = start;
    located = true;
  }

  if (!located) {
#if SHELL_DEBUG == 1
    LOG_WARN("homeui_top_nav_patch: no %zu-byte AppError button body; "
             "leaving stock", (size_t)kButtonBodySize);
#endif
    return false;
  }

  /* ── 4. Find useInteractivePress slot ───────────────────────────────── */
  uint8_t press_slot = 0;
  if (!find_nav_press_slot(img, hook, &press_slot)) {
#if SHELL_DEBUG == 1
    LOG_WARN("homeui_top_nav_patch: useInteractivePress not called; "
             "leaving stock");
#endif
    return false;
  }

  /* ── 5. Decode button props (iconId / title) ────────────────────────── */
  HermesLiteral keys[8] = {}, values[8] = {};
  size_t count = shape.literal_count;
  if (count > 8 ||
      !hermes_literals(img, img.key_buffer,   shape.key_index,   count, keys) ||
      !hermes_literals(img, img.value_buffer, shape.value_index, count, values)) {
#if SHELL_DEBUG == 1
    LOG_ERROR("homeui_top_nav_patch: could not read %zu button props; "
              "leaving stock", count);
#endif
    return false;
  }

  size_t icon_value = 0, title_value = 0;
  for (size_t i = 0; i < count; ++i) {
    if (!literal_is_string(keys[i].kind))
      continue;
    size_t at = 0, len = 0;
    if (!hermes_string(img, keys[i].value, &at, &len))
      continue;
    std::string_view name(reinterpret_cast<const char *>(img.data + at), len);
    if (name == kNavIconProp  && values[i].width == kObjectTableValueSize)
      icon_value  = values[i].offset;
    else if (name == kNavTitleProp && values[i].width == kObjectTableValueSize)
      title_value = values[i].offset;
  }

  if (!icon_value || !title_value) {
#if SHELL_DEBUG == 1
    LOG_WARN("homeui_top_nav_patch: button props missing iconId/title; "
             "leaving stock");
#endif
    return false;
  }

  /* ── 6. Locate top-nav icon-order array ─────────────────────────────── */
  size_t order = 0, order_slot = 0;
  if (!hermes_find_nav_order(img, sacrifice, &order, &order_slot)) {
#if SHELL_DEBUG == 1
    LOG_WARN("homeui_top_nav_patch: top-nav order array not found; "
             "leaving stock");
#endif
    return false;
  }

  /* ── 7. Stage button title via donor string ─────────────────────────── */
  NavTitle title = {};
  bool named = stage_nav_title(img, &title);
  uint32_t label = named ? title.id : empty;
#if SHELL_DEBUG == 1
  if (!named)
    LOG_WARN("homeui_top_nav_patch: no donor for button title; "
             "leaving it blank");
#endif

  /* ── 8. Build replacement values ────────────────────────────────────── */
  unsigned char new_order[kIconOrderSize];
  memcpy(new_order, img.data + order, kIconOrderSize);
  new_order[order_slot]     = static_cast<unsigned char>(entry & 0xFF);
  new_order[order_slot + 1] = static_cast<unsigned char>(entry >> 8);

  unsigned char new_icon[kObjectTableValueSize];
  new_icon[0] = static_cast<unsigned char>(icon_uri & 0xFF);
  new_icon[1] = static_cast<unsigned char>(icon_uri >> 8);

  unsigned char new_title_val[kObjectTableValueSize];
  new_title_val[0] = static_cast<unsigned char>(label & 0xFF);
  new_title_val[1] = static_cast<unsigned char>(label >> 8);

  unsigned char new_body[kButtonBodySize];
  if (!derive_nav_body(shape, press_slot, hook, link_uri, link_prop,
                       new_body)) {
#if SHELL_DEBUG == 1
    LOG_ERROR("homeui_top_nav_patch: derive_nav_body overflow; leaving stock");
#endif
    return false;
  }

  /* ── 9. Apply patches in-place ──────────────────────────────────────── */
  memcpy(hbc.data + order,       new_order,     kIconOrderSize);
  memcpy(hbc.data + icon_value,  new_icon,      kObjectTableValueSize);
  memcpy(hbc.data + icon_at,
         kNewNavIconUri.data(),  kNewNavIconUri.size());
  memcpy(hbc.data + link_at,
         kNewNavLinkUri.data(),  kNewNavLinkUri.size());
  memcpy(hbc.data + title_value, new_title_val, kObjectTableValueSize);
  memcpy(hbc.data + body,        new_body,      kButtonBodySize);

  if (named) {
    memcpy(hbc.data + title.text_at,  title.text,       title.units * 2);
    memcpy(hbc.data + title.entry_at, title.entry,      sizeof(title.entry));
  }

  /* ── 10. Reseal SHA-1 footer ────────────────────────────────────────── */
  size_t file_length = read_u32le(hbc.data + kFileLengthOffset);
  reseal_hbc(hbc.data, file_length);

#if SHELL_DEBUG == 1
  LOG_DEBUG("homeui_top_nav_patch: activated LiteHEN top-nav (semantic) "
            "(hbc_base=0x%llx)", (unsigned long long)hbc.base_offset);
#endif
  return true;
}

} // namespace

#endif /* SHELLUI_HOMEUI_TOP_NAV_PATCH == 1 */

void install_homeui_top_nav_hooks(MonoImage *react_pui) {
#if SHELLUI_HOMEUI_TOP_NAV_PATCH == 1
  if (!react_pui) {
    LOG_ERROR("homeui_top_nav_patch: ReactNative.PUI image missing");
    return;
  }

  g_react_button_set_inverted_icon_source =
      reinterpret_cast<void (*)(MonoObject *, MonoObject *)>(
          Get_Address_of_Method(react_pui, "ReactNative.Views.UI3.View",
                                "ReactButtonShadowNode",
                                "SetinvertedIconSource", 1));
  if (!g_react_button_set_inverted_icon_source) {
    LOG_ERROR("homeui_top_nav_patch: SetinvertedIconSource missing; "
                "focused icon may be blank");
  }

  const uint64_t set_icon_source =
      Get_Address_of_Method(react_pui, "ReactNative.Views.UI3.View",
                            "ReactButtonShadowNode", "SetIconSource", 1);
  if (!set_icon_source) {
    LOG_ERROR("homeui_top_nav_patch: SetIconSource missing");
    return;
  }

  const bool installed = InstallDetour(
      set_icon_source,
      reinterpret_cast<void *>(&ReactButtonShadowNode_SetIconSource_Hook),
      reinterpret_cast<void **>(&g_react_button_set_icon_source_orig));
  LOG_DEBUG(installed ? "homeui_top_nav_patch: SetIconSource hooked "
                          "(invertedIcon mirror for LiteHEN)"
                        : "homeui_top_nav_patch: SetIconSource detour failed");
#else
  (void)react_pui;
#endif
}

void patch_homeui_top_nav(unsigned char *buffer, int *size_ptr,
                          int buffer_capacity) {
#if SHELLUI_HOMEUI_TOP_NAV_PATCH == 1
  if (!buffer || !size_ptr || *size_ptr <= 0) {
    return;
  }

  HbcView hbc = {};
  const size_t visible_size = (size_t)*size_ptr;
  const size_t capacity =
      buffer_capacity > *size_ptr ? (size_t)buffer_capacity : visible_size;

  for (const SourceBundleFormat &format : kSourceBundleFormats) {
    SourceBundleView source_bundle = {};
    if (locate_source_bundle(buffer, visible_size, capacity, format,
                             &source_bundle)) {
      patch_source_homeui_top_nav(source_bundle, format.kind);
      return;
    }
  }

  if (!locate_hbc(buffer, visible_size, capacity, &hbc)) {
#if SHELL_DEBUG == 1
    const unsigned char b0 = visible_size > 0 ? buffer[0] : 0;
    const unsigned char b1 = visible_size > 1 ? buffer[1] : 0;
    const unsigned char b2 = visible_size > 2 ? buffer[2] : 0;
    const unsigned char b3 = visible_size > 3 ? buffer[3] : 0;
    LOG_DEBUG("homeui_top_nav_patch: no HBC candidate "
              "(size=%d capacity=%d head=%02x %02x %02x %02x)",
              *size_ptr, buffer_capacity, b0, b1, b2, b3);
#endif
    return;
  }

  patch_hbc_homeui_top_nav(hbc);
#else
  (void)buffer;
  (void)size_ptr;
  (void)buffer_capacity;
#endif
}
