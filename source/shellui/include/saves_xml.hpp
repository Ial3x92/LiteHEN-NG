/* Copyright (C) 2026 LiteHEN contributors
 * Save export/import: dynamic Toolbox XML pages (games list, USB picker,
 * import zip list, destination-profile picker).
 */
#pragma once

#include <string>

void generate_saves_export_xml(std::string &new_xml);
void generate_saves_export_usb_xml(std::string &new_xml);
void generate_saves_import_xml(std::string &new_xml);
void generate_saves_import_user_xml(std::string &new_xml);
