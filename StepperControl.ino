/*
 * StepperControl.ino — NodeMCU + DRV8825 + AccelStepper
 *
 * Single-file Arduino sketch for ESP8266 (NodeMCU).
 * Creates a Wi-Fi Access Point "labst" / "mc142536",
 * serves a web UI to control a stepper motor via DRV8825,
 * and supports OTA firmware updates.
 *
 * Wiring:
 *   DRV8825 STEP  → D2 (GPIO4)
 *   DRV8825 DIR   → D1 (GPIO5)
 *   DRV8825 ENABLE→ D3 (GPIO0)  — active LOW
 *   DRV8825 SLP   → 3.3V (tied together with RESET)
 *   DRV8825 RESET → 3.3V (tied together with SLP)
 *   DRV8825 M0/M1/M2 → set for FULL STEP (all LOW)
 *
 * Full step mode: M0=LOW, M1=LOW, M2=LOW on DRV8825
 *
 * Features:
 *   - Speed 0–1000 RPM
 *   - Timer 1–48 hours (auto-stop)
 *   - CW / CCW direction
 *   - Soft start/stop ramp (2 s)
 *   - OTA update (http://<ip>/update)
 *   - Web UI served from flash (no LittleFS needed)
 *
 * Required Arduino IDE libraries (install via Library Manager):
 *   - AccelStepper
 *   - ArduinoJson
 */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Update.h>
#include <ArduinoOTA.h>
#include <AccelStepper.h>
#include <ArduinoJson.h>

/* ── Wi-Fi Access Point credentials ── */
#define AP_SSID     "labst"
#define AP_PASSWORD "mc142536"
#define AP_IP       IPAddress(192, 168, 4, 1)
#define AP_GATEWAY  IPAddress(192, 168, 4, 1)
#define AP_SUBNET   IPAddress(255, 255, 255, 0)
#define HOSTNAME    "labst"

/* ── Pin map ── */
#define STEP_PIN    4    // D2 → DRV8825 STEP
#define DIR_PIN     5    // D1 → DRV8825 DIR
#define EN_PIN      0    // D3 → DRV8825 ENABLE (active LOW)

/* ── Motor constants (full step) ── */
#define STEPS_PER_REV  200   // 1.8° per step, full step
#define RPM_MIN        0
#define RPM_MAX        1000

/* ── Timer range (seconds) ── */
#define TIMER_MIN_SEC  3600UL
#define TIMER_MAX_SEC  172800UL

/* ── OTA password ── */
#define OTA_PASSWORD   "mc142536"

/* ── Ramp time for soft start/stop (ms) ── */
#define RAMP_TIME_MS   2000

/* ── Global objects ── */
ESP8266WebServer server(80);
AccelStepper stepper(AccelStepper::FULL2WIRE, STEP_PIN, DIR_PIN);

/* ── State ── */
bool        motorRunning    = false;
bool        motorDirectionCW = true;
int         targetRpm       = 0;
uint32_t    timerEndMs      = 0;
bool        timerActive     = false;
uint32_t    rampStartMs     = 0;
int         rampFromRpm     = 0;
bool        ramping         = false;

/* ── Forward declarations ── */
void setupWebServer();
void sendHtml();
void handleRoot();
void handleStart();
void handleStop();
void handleSetSpeed();
void handleSetDirection();
void handleSetTimer();
void handleStatus();
void handleOTA();
void enableDriver(bool on);
void startMotor();
void stopMotor();
void stopMotorImmediate();
int  rpmToStepRate(int rpm);

/* ═══════════════════════════════════════════ */
/*                      SETUP                       */
/* ═══════════════════════════════════════════ */
void setup() {
  Serial.begin(115200);
  Serial.println("\n--- StepperControl starting ---");

  /* ── Pins ── */
  pinMode(STEP_PIN, OUTPUT);
  pinMode(DIR_PIN,  OUTPUT);
  pinMode(EN_PIN,   OUTPUT);
  digitalWrite(EN_PIN, HIGH);     // driver disabled at boot (EN active LOW)
  digitalWrite(STEP_PIN, LOW);
  digitalWrite(DIR_PIN, LOW);

  /* ── Stepper ── */
  stepper.setMaxSpeed(10000.0);
  stepper.setAcceleration(5000.0);
  stepper.setSpeed(0);

  /* ── Wi-Fi Access Point ── */
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(AP_IP, AP_GATEWAY, AP_SUBNET);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());

  /* ── mDNS ── */
  WiFi.hostname(HOSTNAME);
  Serial.print("Connect to AP: ");
  Serial.print(AP_SSID);
  Serial.print(" / ");
  Serial.println(AP_PASSWORD);

  /* ── OTA ── */
  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([]() {
    stopMotor();
    Serial.println("OTA start");
  });
  ArduinoOTA.onEnd([]() {
    Serial.println("\nOTA end — restarting");
  });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    Serial.printf("OTA progress: %u%%\r", (progress / (total / 100)));
  });
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("OTA error: %u\n", error);
  });
  ArduinoOTA.begin();

  /* ── Web server ── */
  setupWebServer();

  Serial.println("Ready. Open http://192.168.4.1 in your browser.");
}

/* ═══════════════════════════════════════════ */
/*                        LOOP                      */
/* ═══════════════════════════════════════════ */
void loop() {
  ArduinoOTA.handle();
  server.handleClient();

  /* ── Timer expiry ── */
  if (timerActive && millis() >= timerEndMs) {
    timerActive = false;
    stopMotor();
    Serial.println("Timer expired — motor stopped");
  }

  /* ── Ramp handling (up or down) ── */
  if (ramping) {
    uint32_t elapsed = millis() - rampStartMs;
    if (elapsed >= RAMP_TIME_MS) {
      ramping = false;
      if (motorRunning) {
        stepper.setSpeed(rpmToStepRate(targetRpm));
      } else {
        stepper.setSpeed(0);
        enableDriver(false);
      }
    } else {
      int currentRpm;
      if (motorRunning) {
        currentRpm = rampFromRpm + ((targetRpm - rampFromRpm) * (long)elapsed) / RAMP_TIME_MS;
      } else {
        currentRpm = rampFromRpm - (rampFromRpm * (long)elapsed) / RAMP_TIME_MS;
        if (currentRpm < 0) currentRpm = 0;
      }
      stepper.setSpeed(rpmToStepRate(currentRpm));
    }
  }

  /* ── Run stepper (non-blocking) ── */
  if (motorRunning || ramping) {
    stepper.runSpeed();
  }
}

/* ═══════════════════════════════════════════ */
/*                MOTOR CONTROL                    */
/* ═══════════════════════════════════════════ */

void enableDriver(bool on) {
  digitalWrite(EN_PIN, on ? LOW : HIGH);
}

int rpmToStepRate(int rpm) {
  if (rpm <= 0) return 0;
  return (long)rpm * STEPS_PER_REV / 60L;
}

void startMotor() {
  if (targetRpm <= 0) return;
  motorRunning = true;
  ramping = true;
  rampStartMs = millis();
  rampFromRpm = stepper.speed() * 60L / STEPS_PER_REV;
  if (rampFromRpm < 0) rampFromRpm = 0;
  stepper.setSpeed(0);
  stepper.setDirection(motorDirectionCW ? AccelStepper::FORWARD : AccelStepper::BACKWARD);
  enableDriver(true);
  Serial.print("Motor started: ");
  Serial.print(targetRpm);
  Serial.println(" RPM");
}

void stopMotor() {
  if (!motorRunning && !ramping) return;
  ramping = true;
  rampStartMs = millis();
  rampFromRpm = stepper.speed() * 60L / STEPS_PER_REV;
  if (rampFromRpm < 0) rampFromRpm = 0;
  motorRunning = false;
  Serial.println("Motor stopping (ramp down)");
}

void stopMotorImmediate() {
  motorRunning = false;
  ramping = false;
  stepper.setSpeed(0);
  enableDriver(false);
  Serial.println("Motor stopped immediately");
}

/* ═══════════════════════════════════════════ */
/*                  WEB SERVER                      */
/* ═══════════════════════════════════════════ */

void setupWebServer() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/start", HTTP_POST, handleStart);
  server.on("/stop", HTTP_POST, handleStop);
  server.on("/setspeed", HTTP_POST, handleSetSpeed);
  server.on("/setdir", HTTP_POST, handleSetDirection);
  server.on("/settimer", HTTP_POST, handleSetTimer);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/update", HTTP_GET, handleOTA);
  server.on("/update", HTTP_POST,
    []() {
      server.sendHeader("Connection", "close");
      server.send(200, "text/plain", Update.hasError() ? "FAIL" : "OK");
      ESP.restart();
    },
    []() {
      HTTPUpload& upload = server.upload();
      if (upload.status == UPLOAD_FILE_START) {
        Update.runAsync(true);
        Update.begin((ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000);
      } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (upload.currentSize) Update.write(upload.buf, upload.currentSize);
      } else if (upload.status == UPLOAD_FILE_END) {
        Update.end(true);
      }
    }
  );
  server.begin();
  Serial.println("Web server started");
}

void handleRoot() {
  sendHtml();
}

void handleStart() {
  if (server.hasArg("plain")) {
    StaticJsonDocument<200> doc;
    DeserializationError err = deserializeJson(doc, server.arg("plain"));
    if (!err) {
      if (doc["rpm"].is<int>()) targetRpm = constrain(doc["rpm"].as<int>(), RPM_MIN, RPM_MAX);
      if (doc["dir"].is<const char*>()) motorDirectionCW = (strcmp(doc["dir"].as<String>().c_str(), "CW") == 0);
      if (doc["timer"].is<uint32_t>()) {
        uint32_t hrs = doc["timer"].as<uint32_t>();
        if (hrs >= 1 && hrs <= 48) {
          timerActive = true;
          timerEndMs = millis() + (uint32_t)hrs * 3600000UL;
        }
      }
    }
  }
  startMotor();
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleStop() {
  stopMotor();
  timerActive = false;
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleSetSpeed() {
  if (server.hasArg("plain")) {
    StaticJsonDocument<200> doc;
    DeserializationError err = deserializeJson(doc, server.arg("plain"));
    if (!err && doc["rpm"].is<int>()) {
      targetRpm = constrain(doc["rpm"].as<int>(), RPM_MIN, RPM_MAX);
      if (motorRunning) {
        ramping = true;
        rampStartMs = millis();
        rampFromRpm = stepper.speed() * 60L / STEPS_PER_REV;
        if (rampFromRpm < 0) rampFromRpm = 0;
      }
    }
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleSetDirection() {
  if (server.hasArg("plain")) {
    StaticJsonDocument<200> doc;
    DeserializationError err = deserializeJson(doc, server.arg("plain"));
    if (!err && doc["dir"].is<const char*>()) {
      motorDirectionCW = (strcmp(doc["dir"].as<String>().c_str(), "CW") == 0);
    }
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleSetTimer() {
  if (server.hasArg("plain")) {
    StaticJsonDocument<200> doc;
    DeserializationError err = deserializeJson(doc, server.arg("plain"));
    if (!err && doc["hours"].is<uint32_t>()) {
      uint32_t hrs = doc["hours"].as<uint32_t>();
      if (hrs >= 1 && hrs <= 48) {
        timerActive = true;
        timerEndMs = millis() + (uint32_t)hrs * 3600000UL;
      }
    }
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

void handleStatus() {
  StaticJsonDocument<512> doc;
  doc["running"]     = motorRunning;
  doc["ramping"]     = ramping;
  doc["rpm"]         = targetRpm;
  doc["currentRpm"]  = motorRunning ? targetRpm : 0;
  doc["direction"]   = motorDirectionCW ? "CW" : "CCW";
  doc["timerActive"] = timerActive;
  doc["timerSec"]    = timerActive ? (timerEndMs - millis()) / 1000UL : 0;
  doc["uptime"]      = millis() / 1000;
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleOTA() {
  String html = "<!DOCTYPE html><html><head><meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>OTA Update</title>"
    "<style>body{font-family:sans-serif;max-width:600px;margin:40px auto;padding:20px;background:#1a1a2e;color:#e6edf3}"
    "h2{color:#27c08a}input[type=file]{margin:10px 0}button{padding:10px 20px;background:#27c08a;color:#fff;border:none;border-radius:4px;cursor:pointer}"
    "a{color:#27c08a}</style></head><body>"
    "<h2>LabStir OTA Firmware Update</h2>"
    "<form method='post' action='/update' enctype='multipart/form-data'>"
    "<input type='file' name='firmware' accept='.bin,.hex'><br><br>"
    "<button type='submit'>Upload &amp; Flash</button>"
    "</form><p><a href='/'>← Back</a></p></body></html>";
  server.send(200, "text/html", html);
}

/* ═══════════════════════════════════════════ */
/*                  HTML UI                         */
/* ═══════════════════════════════════════════ */

void sendHtml() {
  String html = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>LabStir — Stepper Control</title>
<style>
* { box-sizing: border-box; margin: 0; padding: 0; }
body { font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif; background: #0f1419; color: #e6edf3; max-width: 560px; margin: 0 auto; padding: 20px; }
h1 { color: #27c08a; margin-bottom: 20px; font-size: 1.5em; }
.card { background: #1a1a2e; border-radius: 10px; padding: 16px; margin-bottom: 14px; }
.card h2 { font-size: 0.95em; color: #8b949e; margin-bottom: 10px; text-transform: uppercase; letter-spacing: 1px; }
.row { display: flex; align-items: center; justify-content: space-between; margin-bottom: 8px; }
.row label { flex: 1; font-size: 0.9em; }
.row .val { min-width: 60px; text-align: right; font-weight: bold; color: #27c08a; }
input[type=range] { flex: 1; margin: 0 10px; accent-color: #27c08a; }
input[type=number] { width: 70px; padding: 6px 8px; background: #0f1419; border: 1px solid #30363d; border-radius: 4px; color: #e6edf3; text-align: center; }
.btn-group { display: flex; gap: 8px; margin-top: 8px; }
.btn { flex: 1; padding: 12px; border: none; border-radius: 6px; font-size: 0.95em; font-weight: bold; cursor: pointer; transition: background 0.2s; }
.btn-cw { background: #238636; color: #fff; }
.btn-cw.active { background: #2ea043; box-shadow: 0 0 10px rgba(46,160,67,0.5); }
.btn-ccw { background: #da3633; color: #fff; }
.btn-ccw.active { background: #f85149; box-shadow: 0 0 10px rgba(248,81,73,0.5); }
.btn-start { background: #238636; color: #fff; }
.btn-stop { background: #da3633; color: #fff; }
.btn:disabled { opacity: 0.4; cursor: not-allowed; }
.status-dot { display: inline-block; width: 10px; height: 10px; border-radius: 50%; margin-right: 6px; }
.status-dot.on { background: #27c08a; box-shadow: 0 0 6px #27c08a; }
.status-dot.off { background: #484f58; }
#timerDisplay { font-size: 1.1em; color: #27c08a; }
.footer { text-align: center; margin-top: 20px; font-size: 0.8em; color: #484f58; }
</style>
</head>
<body>
<h1>⚙ LabStir</h1>

<div class="card">
  <h2>Status</h2>
  <div class="row">
    <span><span class="status-dot off" id="statusDot"></span><span id="statusText">Stopped</span></span>
  </div>
  <div class="row"><span>Direction</span><span class="val" id="dirDisplay">CW</span></div>
  <div class="row"><span>Speed</span><span class="val" id="rpmDisplay">0 RPM</span></div>
  <div class="row"><span>Timer</span><span class="val" id="timerDisplay">--:--</span></div>
</div>

<div class="card">
  <h2>Speed</h2>
  <div class="row">
    <label>0</label>
    <input type="range" id="speedSlider" min="0" max="1000" value="0" step="10">
    <label>1000</label>
  </div>
  <div class="row"><span>RPM</span><span class="val" id="speedVal">0</span></div>
</div>

<div class="card">
  <h2>Direction</h2>
  <div class="btn-group">
    <button class="btn btn-cw active" id="btnCW" onclick="setDir('CW')">↻ CW</button>
    <button class="btn btn-ccw" id="btnCCW" onclick="setDir('CCW')">↺ CCW</button>
  </div>
</div>

<div class="card">
  <h2>Timer</h2>
  <div class="row">
    <label>Hours (1–48)</label>
    <input type="number" id="timerHours" min="1" max="48" value="1">
  </div>
</div>

<div class="card">
  <h2>Control</h2>
  <div class="btn-group">
    <button class="btn btn-start" id="btnStart" onclick="doStart()">▶ Start</button>
    <button class="btn btn-stop" id="btnStop" onclick="doStop()">■ Stop</button>
  </div>
</div>

<div class="footer">
  <a href="/update">OTA Update</a> &nbsp;|&nbsp; LabStir
</div>

<script>
function poll() {
  fetch('/status').then(r => r.json()).then(d => {
    document.getElementById('statusDot').className = 'status-dot ' + (d.running ? 'on' : 'off');
    document.getElementById('statusText').textContent = d.running ? 'Running' : 'Stopped';
    document.getElementById('dirDisplay').textContent = d.direction;
    document.getElementById('rpmDisplay').textContent = d.currentRpm + ' RPM';
    document.getElementById('speedVal').textContent = d.rpm + ' RPM';
    document.getElementById('speedSlider').value = d.rpm;
    if (d.timerActive) {
      var s = d.timerSec;
      var h = Math.floor(s / 3600);
      var m = Math.floor((s % 3600) / 60);
      var sec = s % 60;
      document.getElementById('timerDisplay').textContent = h + 'h ' + m + 'm ' + sec + 's';
    } else {
      document.getElementById('timerDisplay').textContent = '--:--';
    }
    document.getElementById('btnCW').classList.toggle('active', d.direction === 'CW');
    document.getElementById('btnCCW').classList.toggle('active', d.direction === 'CCW');
    document.getElementById('btnStart').disabled = d.running;
    document.getElementById('btnStop').disabled = !d.running;
  });
}
function doStart() {
  var rpm = parseInt(document.getElementById('speedSlider').value);
  var dir = document.getElementById('btnCW').classList.contains('active') ? 'CW' : 'CCW';
  var hrs = parseInt(document.getElementById('timerHours').value) || 1;
  fetch('/start', { method: 'POST', headers: {'Content-Type':'application/json'},
    body: JSON.stringify({rpm: rpm, dir: dir, timer: hrs}) });
}
function doStop() {
  fetch('/stop', { method: 'POST' });
}
function setSpeed() {
  var rpm = parseInt(document.getElementById('speedSlider').value);
  document.getElementById('speedVal').textContent = rpm + ' RPM';
  fetch('/setspeed', { method: 'POST', headers: {'Content-Type':'application/json'},
    body: JSON.stringify({rpm: rpm}) });
}
function setDir(dir) {
  fetch('/setdir', { method: 'POST', headers: {'Content-Type':'application/json'},
    body: JSON.stringify({dir: dir}) });
  document.getElementById('btnCW').classList.toggle('active', dir === 'CW');
  document.getElementById('btnCCW').classList.toggle('active', dir === 'CCW');
}
function setTimer() {
  var hrs = parseInt(document.getElementById('timerHours').value) || 1;
  fetch('/settimer', { method: 'POST', headers: {'Content-Type':'application/json'},
    body: JSON.stringify({hours: hrs}) });
}
document.getElementById('speedSlider').addEventListener('input', setSpeed);
setInterval(poll, 1000);
poll();
</script>
</body>
</html>)rawliteral";
  server.send(200, "text/html", html);
}