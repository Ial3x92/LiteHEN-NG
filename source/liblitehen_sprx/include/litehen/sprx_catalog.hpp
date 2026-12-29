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

#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace litehen::sprx {

struct SprxManifestEntry {
  std::string id;
  std::string path;
  std::vector<std::string> exact_title_ids;
  std::vector<std::string> title_id_prefixes;
  bool enabled = true;
  bool auto_start = false;
  int32_t priority = 0;
  std::vector<std::string> dependencies;
};

struct SprxCatalogIssue {
  size_t line = 0;
  std::string plugin_id;
  std::string message;
};

struct SprxOperationResult {
  bool success = false;
  std::string error;

  explicit operator bool() const { return success; }
};

enum class SprxTargetScope {
  CurrentGame,
  AllGames,
};

struct SprxInventoryEntry {
  std::string id;
  std::string path;
  bool enabled = true;
  bool auto_start = false;
  int32_t priority = 0;
  bool matches_current_target = false;
  bool loaded_for_current_target = false;
  bool configured = true;
  std::string target_summary;
  std::string current_target_title_id;
  std::vector<std::string> dependencies;
};

/**
 * Strict, dependency-aware catalog for externally installed SPRX/PRX files.
 *
 * Manifest format:
 *
 *   [plugin.fps-overlay]
 *   path=/data/LiteHEN/sprx/fps-overlay.sprx
 *   exact_title_ids=CUSA12345,CUSA67890
 *   title_id_prefixes=PPSA
 *   auto_start=true
 *   priority=100
 *   dependencies=common-runtime
 */
class SprxCatalog final {
public:
  bool parse(std::string_view text,
             std::vector<SprxCatalogIssue> *issues = nullptr);
  bool load_file(std::string_view path,
                 std::vector<SprxCatalogIssue> *issues = nullptr);

  const std::vector<SprxManifestEntry> &entries() const noexcept {
    return entries_;
  }

  const SprxManifestEntry *find(std::string_view id) const noexcept;

  bool set_enabled(std::string_view id, bool enabled) noexcept;
  bool set_auto_start(std::string_view id, bool auto_start) noexcept;
  bool upsert(const SprxManifestEntry &entry);
  bool remove(std::string_view id) noexcept;
  std::string serialize() const;

  static std::string format_target_summary(const SprxManifestEntry &entry);
  static std::string make_id_from_filename(std::string_view filename);

  bool matches(const SprxManifestEntry &entry,
               std::string_view title_id) const noexcept;

  /**
   * Returns deterministic startup order for a Title ID. Dependencies are
   * included even when they are not marked auto_start. An empty result means
   * no matching auto-start entries or a dependency/cycle validation failure.
   */
  std::vector<const SprxManifestEntry *>
  startup_order(std::string_view title_id,
                std::vector<SprxCatalogIssue> *issues = nullptr) const;

  /**
   * Returns deterministic load order for one specific entry and its transitive
   * dependencies against a Title ID (regardless of auto_start).
   */
  std::vector<const SprxManifestEntry *>
  load_order_for(std::string_view id, std::string_view title_id,
                 std::vector<SprxCatalogIssue> *issues = nullptr) const;

private:
  std::vector<SprxManifestEntry> entries_;
};

/** Serialized catalog persistence. Mutations are atomically written to disk. */
class SprxCatalogStore final {
public:
  bool load(std::string_view path,
            std::vector<SprxCatalogIssue> *issues = nullptr);
  bool reload(std::vector<SprxCatalogIssue> *issues = nullptr);

  std::vector<SprxInventoryEntry> inventory() const;
  /** Returns a consistent copy; callers never observe mutable store state. */
  SprxCatalog snapshot() const;
  SprxOperationResult set_enabled(std::string_view id, bool enabled);
  SprxOperationResult set_auto_start(std::string_view id, bool auto_start);
  SprxOperationResult upsert(const SprxManifestEntry &entry);
  SprxOperationResult remove(std::string_view id);

  std::string path() const;
  bool loaded() const;

private:
  SprxOperationResult persist_locked();

  mutable std::mutex mutex_;
  SprxCatalog catalog_;
  std::string path_;
  bool loaded_ = false;
};

} // namespace litehen::sprx
