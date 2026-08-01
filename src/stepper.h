/*
 * stepper.h - DRV8825 bipolar stepper control backed by AccelStepper.
 *
 * Continuous rotation (CW / CCW) is achieved with AccelStepper's DRIVER
 * interface: a far target makes the motor accelerate to the requested speed
 * and hold it; a sign flip on the target reverses it; stop()/moveTo(current)
 * decelerates to a standstill. AccelStepper owns STEP and DIR pin toggling;
 * the ENABLE (active-LOW) line is driven explicitly so we keep a clean
 * coasts-to-disabled stop when soft-ramping is off.
 *
 * SLP and nRESET are tied to 3.3 V on the PCB, so hardResetDriver() is a
 * no-op for the pins and only recenters the motor position counter.
 */
#ifndef STEPPER_H
#define STEPPER_H

#include <AccelStepper.h>
#include <Arduino.h>
#include "config.h"

class Stepper {
public:
  Stepper() : motor(AccelStepper::DRIVER, PIN_STEP, PIN_DIR) {}

  void begin();
  void setDirection(bool cw);                 // true = CW
  bool getDirection() const { return dirCw; }
  void setTargetRpm(int rpm);                 // 0..RPM_MAX
  void setSoftRamp(bool on) { softRamp = on; }
  void start();
  void stop(bool soft = true);                // soft = ramp down
  void emergencyStop();                       // immediate disable (coast)
  void enableDriver(bool on);                 // ENABLE active LOW
  void hardResetDriver();                     // SLP/RST tied high -> no-op
  bool isRunning() const { return running; }
  int  currentRpm() const;                    // actual speed (RPM)
  int  targetRpm() const { return tgtRpm; }
  void update();                              // call from loop()

private:
  void applyParams();                          // recompute maxSpeed/accel
  void moveContinuous();                       // set far target in current dir

  AccelStepper motor;

  int  tgtRpm   = 0;
  bool running  = false;
  bool softRamp = true;
  bool stopping = false;
  bool dirCw    = true;
  uint32_t enableOffAtMs = 0;                  // deferred disable timestamp
};

#endif // STEPPER_H
