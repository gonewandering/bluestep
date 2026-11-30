// Settings in NVS flash.
#pragma once

#include "settings.h"

namespace config {

// Initialises NVS (erasing it if its layout is from an older IDF) and loads the settings.
// Missing or out-of-range values keep their defaults.
void load(settings::Settings& s);
// Stores one key. Call only at standstill: a flash write stalls both cores for milliseconds.
bool save(const settings::Settings& s, const char* key);

}  // namespace config
