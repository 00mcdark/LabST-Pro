/*
 * stepper.cpp - AccelStepper-backed DRV8825 step generator.
 *
 * Continuous rotation is done with a far target position: AccelStepper's
 * run() accelerates to the configured max speed and keeps the motor turning.
 * A sign change on the target reverses direction; stop()/moveTo(current)
 * decelerates to a standstill. AccelStepper owns the STEP/DIR pin toggling.
 *
 * The ENABLE line (active LOW) is driven explicitly so the driver coasts
 * (outputs disabled) whenever the motor is not actively running, keeping it
 * cool. nSLEEP and nRESET are tied to 3.3 V on the PCB, so hardResetDriver()
 * only recenters the position counter.
 */
#include "stepper.h"

// Large enough that the deceleration window is never reached during a run.
static const long FAR_TARGET = 1000000000L;

void Stepper::begin() {
  pinMode(PIN_STEP,   OUTPUT);
  pinMode(PIN_DIR,    OUTPUT);
  pinMode(PIN_ENABLE, OUTPUT);
  digitalWrite(PIN_STEP, LOW);
  digitalWrite(PIN_DIR,  dirCw ? HIGH : LOW);   // idle default, standard DRV8825: DIR HIGH = CW
  enableDriver(false);                           // ENABLE HIGH = disabled
  motor.stop();                                  // zero speed / clear target
}

void Stepper::enableDriver(bool on) {
  digitalWrite(PIN_ENABLE, on ? LOW : HIGH);     // active LOW
}

void Stepper::hardResetDriver() {
  // nSLEEP / nRESET tied to 3.3 V -> nothing to pulse; re-home the counter.
  motor.setCurrentPosition(0);
}

void Stepper::setDirection(bool cw) {
  dirCw = cw;
  // Keep the idle pin sensible; AccelStepper refreshes it on the next step.
  digitalWrite(PIN_DIR, cw ? HIGH : LOW);
  if (running) moveContinuous();   // re-target so the reversal takes effect
}

void Stepper::setTargetRpm(int rpm) {
  tgtRpm = constrain(rpm, RPM_MIN, RPM_MAX);
  applyParams();                   // re-ramp toward the new max speed if running
}

void Stepper::applyParams() {
  long sps = RPM_TO_STEPS_PER_SEC(tgtRpm);          // steps/sec (>= 0)
  motor.setMaxSpeed(sps > 0 ? (float)sps : 1.0f);    // maxSpeed must be > 0
  if (softRamp && sps > 0) {
    float rampS = (float)SOFT_ACCEL_TIME_MS / 1000.0f;
    long  acc   = max(1L, (long)(sps / rampS));      // 0..max in SOFT_ACCEL_TIME_MS
    motor.setAcceleration((float)acc);
  } else {
    motor.setAcceleration(1e6f);                    // hard start: near-instant
  }
}

void Stepper::moveContinuous() {
  motor.moveTo(dirCw ? FAR_TARGET : -FAR_TARGET);
}

void Stepper::start() {
  if (tgtRpm <= 0) {
    enableDriver(false);
    running = false;
    return;
  }
  hardResetDriver();            // re-home position counter
  applyParams();
  digitalWrite(PIN_DIR, dirCw ? HIGH : LOW);
  enableDriver(true);           // ENABLE LOW = awake
  moveContinuous();
  running  = true;
  stopping = false;
}

void Stepper::stop(bool soft) {
  if (!running) return;
  stopping = soft && softRamp;
  if (stopping) {
    motor.stop();                // decelerate to a standstill over accel
  } else {
    motor.setSpeed(0);           // hard stop: no decel
    running = false;
    stopping = false;
    enableDriver(false);         // coast: disable driver outputs
  }
}

void Stepper::emergencyStop() {
  running = false;
  stopping = false;
  motor.stop();
  motor.setSpeed(0);
  enableDriver(false);           // immediate coast
}

void Stepper::update() {
  if (!running) return;
  motor.run();                   // advance one step, ramping speed as needed

  if (stopping && !motor.isRunning()) {
    running  = false;
    stopping = false;
    motor.setSpeed(0);
    enableDriver(false);
  }
}

int Stepper::currentRpm() const {
  // AccelStepper speed() is the live steps/sec (sign = direction).
  long sps = (long)round(motor.speed());
  long rpm = (sps * 60L) / STEPS_PER_REV;
  return (int)constrain(rpm, RPM_MIN, RPM_MAX);
}
