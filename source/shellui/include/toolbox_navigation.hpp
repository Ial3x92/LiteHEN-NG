/* Copyright (C) 2025 OnionHEN / LightningMods
 * Modifications (C) 2026 LiteHEN / Ial3x92
 *
 * Single programmatic navigation primitive for dynamic Legacy Settings pages.
 * Pushes a Settings.Plugins resource (e.g. "plugin_config.xml") onto the active
 * page stack via UIManager.Instance.Push. The resource is resolved by the
 * GetManifestResourceStream hook, so dynamic XML is served as usual.
 */

#pragma once

/** Push @p resource (relative, e.g. "plugin_config.xml") on the page stack. */
bool toolbox_push_resource(const char *resource);
