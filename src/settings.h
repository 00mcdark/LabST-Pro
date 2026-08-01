/*
 * settings.h - persistent settings stored as JSON in LittleFS.
 * Written only on user changes to limit flash wear.
 */
#ifndef SETTINGS_H
#define SETTINGS_H

#include <Arduino.h>

struct Settings {
  uint32_t magic      = 0x4C415253;  // "LARS"
  int      rpm          = 300;       // 0..1000 (full-step)
  bool     direction    = true;      // true = CW (DIR HIGH)
  bool     softStart    = true;      // ramp up
  bool     softStop     = true;      // ramp down
  uint32_t timerSec     = 3600;      // 1..48 h (seconds); 0 = off
};

bool loadSettings(Settings &s);
bool saveSettings(const Settings &s);

#endif // SETTINGS_H
