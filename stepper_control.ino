#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <WiFiUdp.h>
#include <ArduinoOTA.h>

const char* AP_SSID = "labst";
const char* AP_PASS = "mc142536";

const int STEP_PIN = 0;
const int DIR_PIN  = 2;

ESP8266WebServer server(80);

volatile int direction = 1;
volatile int rpm = 100;
volatile bool running = false;
unsigned long runDurationMs = 0;
unsigned long runStartMs = 0;
unsigned long lastStepMicros = 0;
volatile unsigned long stepsTaken = 0;

String getStatus() {
  String st = running ? "Running" : "Stopped";
  String dirStr = direction > 0 ? "Clockwise" : "Counter-CW";
  return st + "|" + dirStr + "|" + String(rpm) + "|" + String(stepsTaken);
}

void handleRoot() {
  String dirCw  = (direction == 1) ? "#28a745" : "#555";
  String dirCcw = (direction == -1) ? "#28a745" : "#555";
  String status = getStatus();

  int p1 = status.indexOf('|');
  int p2 = status.indexOf('|', p1 + 1);
  int p3 = status.indexOf('|', p2 + 1);
  String stText = status.substring(0, p1);
  String dirText = status.substring(p1 + 1, p2);
  String rpmText = status.substring(p2 + 1, p3);
  String stepsText = status.substring(p3 + 1);

  String html = "<!DOCTYPE html><html><head><meta charset='UTF-8'>";
  html += "<meta name='viewport' content='width=device-width, initial-scale=1.0'>";
  html += "<title>Stepper Control</title>";
  html += "<style>";
  html += "* { box-sizing: border-box; font-family: Arial, sans-serif; }";
  html += "body { background: #1a1a1a; color: #eee; padding: 20px; max-width: 400px; margin: 0 auto; }";
  html += "h2 { text-align: center; margin-bottom: 20px; }";
  html += ".group { background: #2a2a2a; border-radius: 8px; padding: 15px; margin-bottom: 15px; }";
  html += ".group-title { font-weight: bold; margin-bottom: 10px; color: #4db8ff; }";
  html += "label { display: block; margin: 8px 0 4px; font-size: 14px; }";
  html += "input[type=number], select { width: 100%; padding: 8px; background: #333; color: #fff; border: 1px solid #555; border-radius: 4px; }";
  html += "input[type=range] { width: 100%; }";
  html += ".btn-row { display: flex; gap: 10px; margin-top: 10px; }";
  html += "button { flex: 1; padding: 10px; border: none; border-radius: 4px; cursor: pointer; font-weight: bold; color: #fff; }";
  html += ".btn-start { background: #28a745; }";
  html += ".btn-stop { background: #dc3545; }";
  html += ".btn-dir-cw { background: " + dirCw + "; }";
  html += ".btn-dir-ccw { background: " + dirCcw + "; }";
  html += ".status { background: #333; padding: 10px; border-radius: 4px; margin-top: 10px; font-size: 13px; }";
  html += ".status span { color: #4db8ff; }";
  html += ".ota-section { text-align: center; margin-top: 20px; }";
  html += ".ota-section button { background: #6f42c1; width: 100%; }";
  html += "</style></head><body>";
  html += "<h2>Stepper Motor Control</h2>";

  html += "<div class='group'><div class='group-title'>Direction</div>";
  html += "<div class='btn-row'>";
  html += "<button class='btn-dir-cw' onclick='setDir(1)'>Clockwise</button>";
  html += "<button class='btn-dir-ccw' onclick='setDir(-1)'>Counter-CW</button>";
  html += "</div></div>";

  html += "<div class='group'><div class='group-title'>Speed (RPM): <span id='rpmVal'>" + String(rpm) + "</span></div>";
  html += "<input type='range' min='0' max='1500' value='" + String(rpm) + "' id='rpm' oninput='document.getElementById(\"rpmVal\").textContent=this.value'>";
  html += "<button style='margin-top:10px;width:100%;background:#007bff;' onclick='setRpm()'>Set RPM</button></div>";

  html += "<div class='group'><div class='group-title'>Run Time</div>";
  html += "<label>Preset:</label>";
  html += "<select id='duration'>";
  html += "<option value='0'>Continuous</option>";
  html += "<option value='1'>1 minute</option>";
  html += "<option value='5'>5 minutes</option>";
  html += "<option value='15'>15 minutes</option>";
  html += "<option value='30'>30 minutes</option>";
  html += "<option value='60'>60 minutes</option>";
  html += "<option value='120'>2 hours</option>";
  html += "<option value='360'>6 hours</option>";
  html += "<option value='720'>12 hours</option>";
  html += "<option value='1440'>24 hours</option>";
  html += "<option value='2880'>48 hours</option>";
  html += "</select>";
  html += "<label>OR Custom Minutes (0-60):</label>";
  html += "<input type='number' id='customMin' min='0' max='60' placeholder='Minutes'>";
  html += "<label>OR Custom Hours (1-48):</label>";
  html += "<input type='number' id='customHr' min='1' max='48' placeholder='Hours'>";
  html += "</div>";

  html += "<div class='group'>";
  html += "<div class='btn-row'>";
  html += "<button class='btn-start' onclick='startMotor()'>START</button>";
  html += "<button class='btn-stop' onclick='stopMotor()'>STOP</button>";
  html += "</div></div>";

  html += "<div class='status'>";
  html += "Status: <span id='status'>" + stText + "</span><br>";
  html += "Direction: <span id='dirStatus'>" + dirText + "</span><br>";
  html += "RPM: <span id='rpmStatus'>" + rpmText + "</span><br>";
  html += "Steps: <span id='stepCount'>" + stepsText + "</span>";
  html += "</div>";

  html += "<div class='ota-section'><button onclick='otaUpdate()'>OTA Update</button></div>";

  html += "<script>";
  html += "function setDir(d){fetch('/dir?val='+d);}";
  html += "function setRpm(){var v=document.getElementById('rpm').value;fetch('/rpm?val='+v);document.getElementById('rpmVal').textContent=v;}";
  html += "function startMotor(){var dur=document.getElementById('duration').value;var cMin=document.getElementById('customMin').value;var cHr=document.getElementById('customHr').value;var url='/start?dur='+dur;if(cMin)url+='&min='+cMin;if(cHr)url+='&hr='+cHr;fetch(url);}";
  html += "function stopMotor(){fetch('/stop');}";
  html += "function otaUpdate(){var host=window.location.hostname;window.open('http://'+host+'/update','_blank');}";
  html += "setInterval(function(){fetch('/status').then(function(r){return r.text();}).then(function(t){var p=t.split('|');document.getElementById('status').textContent=p[0];document.getElementById('dirStatus').textContent=p[1];document.getElementById('rpmStatus').textContent=p[2];document.getElementById('stepCount').textContent=p[3];});},1000);";
  html += "</script></body></html>";

  server.send(200, "text/html", html);
}

void handleStatus() {
  server.send(200, "text/plain", getStatus());
}

void handleDir() {
  if (server.hasArg("val")) {
    direction = server.arg("val").toInt() > 0 ? 1 : -1;
    digitalWrite(DIR_PIN, direction > 0 ? HIGH : LOW);
  }
  server.send(200, "text/plain", "OK");
}

void handleRpm() {
  if (server.hasArg("val")) {
    rpm = constrain(server.arg("val").toInt(), 0, 1500);
  }
  server.send(200, "text/plain", "OK");
}

void handleStart() {
  int preset = 0;
  int customMin = 0;
  int customHr = 0;
  if (server.hasArg("dur")) preset = server.arg("dur").toInt();
  if (server.hasArg("min")) customMin = constrain(server.arg("min").toInt(), 0, 60);
  if (server.hasArg("hr"))  customHr  = constrain(server.arg("hr").toInt(), 1, 48);

  unsigned long ms = 0;
  if (preset > 0) {
    ms = (unsigned long)preset * 60UL * 1000UL;
  }
  if (customMin > 0) ms = (unsigned long)customMin * 60UL * 1000UL;
  if (customHr > 0)  ms = (unsigned long)customHr * 60UL * 60UL * 1000UL;

  runDurationMs = ms;
  runStartMs = millis();
  running = true;
  stepsTaken = 0;
  digitalWrite(DIR_PIN, direction > 0 ? HIGH : LOW);
  server.send(200, "text/plain", "Started");
}

void handleStop() {
  running = false;
  runDurationMs = 0;
  server.send(200, "text/plain", "Stopped");
}

void setup() {
  pinMode(STEP_PIN, OUTPUT);
  pinMode(DIR_PIN, OUTPUT);
  digitalWrite(STEP_PIN, LOW);
  digitalWrite(DIR_PIN, LOW);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  delay(100);

  MDNS.begin("stepper");

  ArduinoOTA.begin();

  server.on("/", handleRoot);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/dir", HTTP_GET, handleDir);
  server.on("/rpm", HTTP_GET, handleRpm);
  server.on("/start", HTTP_GET, handleStart);
  server.on("/stop", HTTP_GET, handleStop);

  server.on("/update", HTTP_GET, []() {
    server.send(200, "text/html",
      "<form method='POST' action='/update' enctype='multipart/form-data'>"
      "<input type='file' name='update'><input type='submit' value='Update'></form>");
  });
  server.on("/update", HTTP_POST, []() {
    server.sendHeader("Connection", "close");
    server.send(200, "text/plain", (Update.hasError()) ? "FAIL" : "OK");
    ESP.restart();
  }, []() {
    HTTPUpload& upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
      Serial.setDebugOutput(true);
      Update.begin(UPDATE_SIZE_UNKNOWN);
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      Update.write(upload.buf, upload.currentSize);
    } else if (upload.status == UPLOAD_FILE_END) {
      Update.end(true);
    }
  });

  server.begin();
}

void loop() {
  ArduinoOTA.handle();
  server.handleClient();
  MDNS.update();

  if (running) {
    if (runDurationMs > 0 && (millis() - runStartMs >= runDurationMs)) {
      running = false;
      runDurationMs = 0;
    }
  }

  if (running && rpm > 0) {
    unsigned long stepInterval = 60000000UL / ((unsigned long)rpm * 200UL);
    if (micros() - lastStepMicros >= stepInterval) {
      lastStepMicros = micros();
      digitalWrite(STEP_PIN, HIGH);
      delayMicroseconds(2);
      digitalWrite(STEP_PIN, LOW);
      stepsTaken++;
    }
  }
}
