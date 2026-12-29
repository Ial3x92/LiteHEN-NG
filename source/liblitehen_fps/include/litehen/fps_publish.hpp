/* Copyright (C) 2026 LiteHEN / LightningMods */
#pragma once

#include <litehen/fps_sample.h>

namespace litehen {
namespace fps {

bool publish_open();
void publish_close();
void publish(const LiteFpsSample &sample);

} // namespace fps
} // namespace litehen
