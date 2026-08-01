/*
 * main.cpp - Pro Lab Overhead Stirrer firmware (NodeMCU ESP8266)
 *
 *  - Always-on Wi-Fi Access Point "labst" / "mc142536"
 *  - Web UI + REST API + OTA firmware update (LittleFS hosted)
 *  - DRV8825 / NEMA17 via AccelStepper: CW/CCW, 0-1000 RPM, soft start/stop
 *  - Run timer 1h..48h (auto stop)
 *  - Heartbeat LED, software watchdog, persistent settings in LittleFS
 */
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <ESP8266WebServer.h>
#include <ArduinoOTA.h>
#include <LittleFS.h>
#include <Ticker.h>
#include "config.h"
#include "settings.h"
#include "stepper.h"

// Provided by web.cpp / stepper.cpp
extern void          setupWeb();
extern ESP8266WebServer server;

Stepper  stirrer;
Settings settings;

Ticker heartbeat;
Ticker watchdog;

// ---- global state ----
bool     timerActive   = false;
uint32_t timerEndMs    = 0;
volatile bool wdtFed   = false;

// ---- forward declarations ----
void onHeartbeat();
void onWatchdog();
void feedWatchdog();

void setup() {
  Serial.begin(115200);
  Serial.println("\nPro Lab Stirrer booting...");
  delay(200);

  // ---- filesystem ----
  if (!LittleFS.begin()) {
#ifdef FORMAT_FS_ON_FAIL
    LittleFS.format();
    LittleFS.begin();
#else
    Serial.println("LittleFS mount failed");
#endif
  }
  loadSettings(settings);

  // ---- pins ----
  pinMode(PIN_LED,    OUTPUT);
  digitalWrite(PIN_LED, HIGH);            // on-board LED off (inverted)

  // ---- stepper ----
  stirrer.begin();
  stirrer.setDirection(settings.direction);
  stirrer.setTargetRpm(settings.rpm);
  stirrer.setSoftRamp(settings.softStart);

  // ---- Wi-Fi Access Point (always on) ----
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(IPAddress(AP_IP), IPAddress(AP_GATEWAY), IPAddress(AP_SUBNET));
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  Serial.print("AP IP: "); Serial.println(WiFi.softAPIP());

  // ---- mDNS ----
  MDNS.begin(HOSTNAME);

  // ---- OTA ----
  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(AP_PASSWORD);
  ArduinoOTA.begin();

  // ---- web ----
  setupWeb();

  // ---- timers ----
  heartbeat.attach_ms(HEARTBEAT_MS, onHeartbeat);
  watchdog.attach_ms(WATCHDOG_MS, onWatchdog);

  Serial.println("Ready. Connect to Wi-Fi 'labst' / 'mc142536'");
}

void loop() {
  ArduinoOTA.handle();
  MDNS.update();
  server.handleClient();

  stirrer.update();

  // ---- run timer ----
  if (timerActive && millis() >= timerEndMs) {
    timerActive = false;
    stirrer.stop(settings.softStop);
  }

  feedWatchdog();
  delay(10);
}

/* ------------------------------------------------------------------ */
void onHeartbeat() {
  digitalWrite(PIN_LED, !digitalRead(PIN_LED));  // toggle on-board LED
}

void onWatchdog() {
  if (!wdtFed) {
    Serial.println("WATCHDOG: loop stalled, restarting");
    ESP.restart();
  }
  wdtFed = false;
}

void feedWatchdog() {
  wdtFed = true;
}
