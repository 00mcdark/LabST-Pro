/*
 * settings.cpp - JSON-backed settings in LittleFS.
 * Written infrequently (only on user changes) to limit flash wear.
 *
 * NOTE: the JSON key layout changed with this firmware revision; the magic
 * guard prevents an old layout from being misinterpreted.
 */
#include "settings.h"
#include "config.h"
#include <LittleFS.h>
#include <ArduinoJson.h>

bool loadSettings(Settings &s) {
  if (!LittleFS.exists(SETTINGS_FILE)) return false;
  File f = LittleFS.open(SETTINGS_FILE, "r");
  if (!f) return false;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) return false;
  if ((uint32_t)doc["magic"] != s.magic) return false;  // layout changed
  s.rpm         = doc["rpm"]     | s.rpm;
  s.direction   = doc["dir"]     | s.direction;
  s.softStart   = doc["sstart"]  | s.softStart;
  s.softStop    = doc["sstop"]   | s.softStop;
  s.timerSec    = doc["timer"]   | s.timerSec;
  return true;
}

bool saveSettings(const Settings &s) {
  JsonDocument doc;
  doc["magic"]  = s.magic;
  doc["rpm"]    = s.rpm;
  doc["dir"]    = s.direction;
  doc["sstart"] = s.softStart;
  doc["sstop"]  = s.softStop;
  doc["timer"]  = s.timerSec;
  File f = LittleFS.open(SETTINGS_FILE, "w");
  if (!f) return false;
  serializeJson(doc, f);
  f.close();
  return true;
}
