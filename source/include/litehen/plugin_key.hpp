/* Copyright (C) 2026 LiteHEN / LightningMods
 *
 * Key of a .plugin file for its pid file in /system_tmp (same scheme as the
 * payloads): "plugin_<file name without .plugin>". The daemon writes the pid
 * file when it launches the plugin; ShellUI reads it to show the toggle state.
 * /system_tmp is cleared at every console boot, so toggles start off.
 */
#pragma once

#include <string>

inline std::string litehen_plugin_key(const std::string &path) {
  const size_t slash = path.find_last_of('/');
  std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
  if (name.size() > 7 && name.compare(name.size() - 7, 7, ".plugin") == 0)
    name.resize(name.size() - 7);
  for (char &c : name)
    if (c == '/' || c == '\\')
      c = '_';
  return "plugin_" + name;
}
