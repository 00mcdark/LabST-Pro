/*
 * Pro Lab Overhead Stirrer  (NodeMCU ESP8266 + DRV8825 + NEMA17)
 *
 * config.h  -  Pin map, wiring constants and motor math.
 *
 * DRV8825 wiring for THIS build:
 *  - SLP (nSLEEP) and nRESET are tied together and to 3.3 V on the PCB, so the
 *    driver is always enabled (awake) and never in reset from firmware. The only
 *    driver pins the MCU drives are STEP, DIR and ENABLE (active LOW).
 *  - Microstep pins M0/M1/M2 are tied for FULL STEP (M0=0, M1=0, M2=0).
 *  - 1.8 deg/step full -> 200 steps/rev (no microstepping).
 *
 * Speed is produced by the AccelStepper library in software (loop-driven
 * runSpeed/run). 1000 RPM -> 3333 steps/sec (300 us period), easily handled by
 * the ESP8266.
 */
#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

/* ------------------------------------------------------------------ */
/*  Wi-Fi Access Point (controller is ALWAYS the AP)                    */
/* ------------------------------------------------------------------ */
#define AP_SSID      "labst"
#define AP_PASSWORD  "mc142536"
#define AP_IP        192, 168, 4, 1
#define AP_GATEWAY   192, 168, 4, 1
#define AP_SUBNET    255, 255, 255, 0
#define HOSTNAME     "labst"

/* ------------------------------------------------------------------ */
/*  Pin map  (NodeMCU / ESP-12E  ->  GPIO numbers)                       */
/* ------------------------------------------------------------------ */
// DRV8825 (firmware driven). SLP & nRESET are tied to 3.3 V on the PCB.
#define PIN_STEP      4    // D2  -> DRV8825 STEP
#define PIN_DIR       5    // D1  -> DRV8825 DIR
#define PIN_ENABLE    14   // D5  -> DRV8825 ENABLE (active LOW; HIGH = disabled)

// Status / heartbeat
#define PIN_LED       2    // D4  -> on-board LED (inverted: LOW lights it)

/* ------------------------------------------------------------------ */
/*  Motor constants                                                    */
/* ------------------------------------------------------------------ */
#define MOTOR_STEPS_PER_REV   200   // 1.8 deg, full step
#define MICROSTEPPING         1     // full step (M0=M1=M2=0)
#define STEPS_PER_REV         (MOTOR_STEPS_PER_REV * MICROSTEPPING)  // 200

// RPM <-> step rate
//   steps/sec = RPM * STEPS_PER_REV / 60
#define RPM_TO_STEPS_PER_SEC(rpm)  ((long)(rpm) * (long)STEPS_PER_REV / 60L)

#define RPM_MIN    0
#define RPM_MAX    1000

/* Run timer window (hours). 0 = timer off. */
#define TIMER_HOURS_MIN   1
#define TIMER_HOURS_MAX   48

/* ------------------------------------------------------------------ */
/*  Timing / behaviour                                                 */
/* ------------------------------------------------------------------ */
#define SOFT_ACCEL_TIME_MS   1500   // ramp time (soft start/stop), 0..max
#define HEARTBEAT_MS         500
#define ENABLE_TIMEOUT_MS    3000   // disable driver this long after run ends
#define WATCHDOG_MS          8000    // software watchdog; restart if loop stalls

/* ------------------------------------------------------------------ */
/*  Persistent settings path (LittleFS, wear friendly)                 */
/* ------------------------------------------------------------------ */
#define SETTINGS_FILE  "/settings.json"

#endif // CONFIG_H
