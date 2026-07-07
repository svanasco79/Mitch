#include <Arduino.h>
#include "config.h"
#include "protocol.h"
#include "show_cues.h"

// The Ignitor Box is authoritative for everything safety-relevant: the ready
// switch, continuity testing, cue timing, and firing. The Detonator Box only
// ever sends button events here and displays whatever status we report back.
#define linkSerial Serial1

// Polled every loop iteration rather than interrupt-driven: on the Mega,
// only pins 2, 3, and 18-21 support attachInterrupt, and the hardware
// reference fixes this switch at pin 22. The main loop has no blocking
// delay() calls (the continuity test and fire pulse are both non-blocking
// state machines), so a poll is effectively as fast as an interrupt here.
bool armedFlag = false;

enum TestPhase : uint8_t { TEST_PHASE_IDLE, TEST_PHASE_SETTLE, TEST_PHASE_SAMPLE };

IgnitorState state = IGN_NOT_TESTED;
bool bypassed = false;
uint8_t currentCue = 0xFF;
unsigned long cueStartMs = 0;

TestPhase testPhase = TEST_PHASE_IDLE;
uint8_t testRelayIndex = 0;
unsigned long testPhaseStartMs = 0;
uint16_t sampleCount = 0;
uint16_t passCount = 0;
bool anyTestFailed = false;
uint8_t firstFailedRelayNumber = 0xFF;

bool firePulseActive = false;
unsigned long firePulseStartMs = 0;
uint8_t firingRelayIndex = 0xFF;

unsigned long lastStatusBroadcastMs = 0;

void allRelaysOff() {
  for (uint8_t i = 0; i < RELAY_COUNT; i++) digitalWrite(RELAY_PINS[i], LOW);
  digitalWrite(PIN_RELAY_FIRE, LOW);
  digitalWrite(PIN_RELAY_CONT, LOW);
}

// Called first thing every loop iteration, before anything else touches a
// relay. This is a software-level backstop only — per the hardware
// reference, the switch must also gate relay power directly at the
// hardware level, independent of firmware.
void pollReadySwitch() {
  bool nowArmed = (digitalRead(PIN_READY_SWITCH) == HIGH);
  if (armedFlag && !nowArmed) {
    allRelaysOff();
    firePulseActive = false;
    testPhase = TEST_PHASE_IDLE;
  }
  armedFlag = nowArmed;
}

void startRelayTestPhase() {
  digitalWrite(PIN_RELAY_CONT, RELAY_ACTIVE);
  digitalWrite(RELAY_PINS[testRelayIndex], RELAY_ACTIVE);
  testPhaseStartMs = millis();
  sampleCount = 0;
  passCount = 0;
  testPhase = TEST_PHASE_SETTLE;
}

void beginContinuityTest() {
  allRelaysOff();
  testRelayIndex = 0;
  anyTestFailed = false;
  firstFailedRelayNumber = 0xFF;
  state = IGN_TESTING;
  startRelayTestPhase();
}

// Non-blocking: one relay at a time, SETTLE_MS then a TEST_MS sampling
// window, so the main loop keeps handling RS485 and status broadcast
// throughout the ~3s-per-relay / ~1 minute full-bank test.
void updateContinuityTest() {
  if (testPhase == TEST_PHASE_IDLE) return;
  unsigned long elapsed = millis() - testPhaseStartMs;

  if (testPhase == TEST_PHASE_SETTLE) {
    if (elapsed >= SETTLE_MS) {
      testPhase = TEST_PHASE_SAMPLE;
      testPhaseStartMs = millis();
      sampleCount = 0;
      passCount = 0;
    }
    return;
  }

  // TEST_PHASE_SAMPLE
  int reading = analogRead(PIN_SENSE);
  sampleCount++;
  if (reading < SENSE_THRESHOLD) passCount++;
  digitalWrite(LED_BUILTIN, reading < SENSE_THRESHOLD ? HIGH : LOW);

  if (millis() - testPhaseStartMs >= TEST_MS) {
    bool pass = sampleCount > 0 && ((float)passCount / (float)sampleCount) >= CONT_FRACTION;
    digitalWrite(RELAY_PINS[testRelayIndex], LOW);
    if (!pass) {
      anyTestFailed = true;
      if (firstFailedRelayNumber == 0xFF) {
        firstFailedRelayNumber = RELAY_NUMBER_BASE + testRelayIndex;
      }
    }
    testRelayIndex++;
    if (testRelayIndex >= RELAY_COUNT) {
      digitalWrite(PIN_RELAY_CONT, LOW);
      testPhase = TEST_PHASE_IDLE;
      bypassed = false;
      state = anyTestFailed ? IGN_TEST_FAILED : IGN_READY;
    } else {
      startRelayTestPhase();
    }
  }
}

void fireRelay(uint8_t relayIndex) {
  digitalWrite(RELAY_PINS[relayIndex], RELAY_ACTIVE);
  digitalWrite(PIN_RELAY_FIRE, RELAY_ACTIVE);
  firingRelayIndex = relayIndex;
  firePulseActive = true;
  firePulseStartMs = millis();
}

// Non-blocking pulse-and-auto-release: a fired relay stays energized for
// RELAY_PULSE_MS then de-energizes on its own, without a blocking delay().
void updateFirePulse() {
  if (!firePulseActive) return;
  if (millis() - firePulseStartMs >= RELAY_PULSE_MS) {
    digitalWrite(RELAY_PINS[firingRelayIndex], LOW);
    digitalWrite(PIN_RELAY_FIRE, LOW);
    firePulseActive = false;
    firingRelayIndex = 0xFF;
  }
}

void startShow() {
  currentCue = 0;
  cueStartMs = millis();
  fireRelay(SHOW_CUES[0].relayNumber - RELAY_NUMBER_BASE);
  state = IGN_RUNNING;
}

void advanceCue() {
  currentCue++;
  if (currentCue >= SHOW_CUE_COUNT) {
    state = IGN_SHOW_COMPLETE;
    currentCue = 0xFF;
    return;
  }
  cueStartMs = millis();
  fireRelay(SHOW_CUES[currentCue].relayNumber - RELAY_NUMBER_BASE);
}

void handleButtonEvent(uint8_t cmd) {
  if (!armedFlag) return; // the ready switch gates every operator action, not just firing

  switch (cmd) {
    case CMD_BTN_TEST:
      if (state == IGN_NOT_TESTED || state == IGN_TEST_FAILED || state == IGN_SHOW_COMPLETE) {
        beginContinuityTest();
      }
      break;

    case CMD_BTN_BYPASS_TEST:
      if (state == IGN_NOT_TESTED || state == IGN_TEST_FAILED || state == IGN_SHOW_COMPLETE) {
        bypassed = true;
        state = IGN_READY;
      }
      break;

    case CMD_BTN_START:
      if (state == IGN_READY) {
        startShow();
      }
      break;

    case CMD_BTN_SKIP:
      if (state == IGN_RUNNING) {
        advanceCue();
      }
      break;

    default:
      break;
  }
}

void broadcastStatus() {
  StatusPayload status;
  status.state = state;
  status.armed = armedFlag ? 1 : 0;
  status.bypassed = bypassed ? 1 : 0;
  status.cueIndex = currentCue;
  if (state == IGN_RUNNING) {
    unsigned long elapsed = millis() - cueStartMs;
    unsigned long durationMs = SHOW_CUES[currentCue].burnMs;
    status.secondsLeft = (durationMs > elapsed) ? (uint16_t)((durationMs - elapsed) / 1000) : 0;
  } else {
    status.secondsLeft = 0;
  }
  status.testProgressRelayIndex = (testPhase != TEST_PHASE_IDLE) ? testRelayIndex : 0xFF;
  status.firstFailedRelayNumber = firstFailedRelayNumber;

  uint8_t payload[8];
  encodeStatusPayload(status, payload);
  linkSend(linkSerial, PIN_RS485_EN, CMD_STATUS, payload, sizeof(payload));
}

void setup() {
  Serial.begin(USB_DEBUG_BAUD);
  linkSerial.begin(LINK_BAUD_RATE);
  pinMode(PIN_RS485_EN, OUTPUT);
  digitalWrite(PIN_RS485_EN, LOW); // idle = receive

  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    pinMode(RELAY_PINS[i], OUTPUT);
    digitalWrite(RELAY_PINS[i], LOW);
  }
  pinMode(PIN_RELAY_FIRE, OUTPUT);
  digitalWrite(PIN_RELAY_FIRE, LOW);
  pinMode(PIN_RELAY_CONT, OUTPUT);
  digitalWrite(PIN_RELAY_CONT, LOW);
  pinMode(PIN_SENSE, INPUT);
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(PIN_READY_SWITCH, INPUT);

  armedFlag = (digitalRead(PIN_READY_SWITCH) == HIGH);
  state = armedFlag ? IGN_NOT_TESTED : IGN_ESTOPPED;
}

void loop() {
  pollReadySwitch();

  if (!armedFlag) {
    state = IGN_ESTOPPED;
  } else if (state == IGN_ESTOPPED) {
    // A safety stop invalidates any prior test/bypass; require a fresh one.
    state = IGN_NOT_TESTED;
    bypassed = false;
  }

  updateContinuityTest();
  updateFirePulse();

  if (state == IGN_RUNNING) {
    unsigned long elapsed = millis() - cueStartMs;
    if (elapsed >= SHOW_CUES[currentCue].burnMs) {
      advanceCue();
    }
  }

  // Bounded to 30ms (comfortably more than one max-length frame takes at
  // 9600 baud) so a stuck/slow transmission can't meaningfully delay the
  // next pollReadySwitch() call.
  if (linkSerial.available()) {
    uint8_t cmd, len, payload[LINK_MAX_PAYLOAD];
    if (linkReceive(linkSerial, 30, &cmd, payload, &len)) {
      handleButtonEvent(cmd);
    }
  }

  if (millis() - lastStatusBroadcastMs >= LINK_STATUS_INTERVAL_MS) {
    lastStatusBroadcastMs = millis();
    broadcastStatus();
  }
}
