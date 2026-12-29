/* Copyright (C) 2026 OnionHEN / LightningMods */
/* Modifications (C) 2026 LiteHEN / Ial3x92 */
#pragma once

#include <litehen/fps_sample.h>

namespace litehen {
namespace fps {

bool publish_open();
void publish_close();
void publish(const LiteFpsSample &sample);

} // namespace fps
} // namespace litehen
