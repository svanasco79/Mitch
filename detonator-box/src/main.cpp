#include <Arduino.h>
#include <SoftwareSerial.h>
#include <LiquidCrystal.h>
#include "config.h"
#include "protocol.h"

SoftwareSerial linkSerial(PIN_LINK_RX, PIN_LINK_TX);
LiquidCrystal lcd(LCD_RS, LCD_EN, LCD_D4, LCD_D5, LCD_D6, LCD_D7);

enum SystemState {
  STATE_ESTOPPED,
  STATE_NOT_TESTED,
  STATE_TEST_FAILED,
  STATE_RUNNING,
  STATE_SHOW_COMPLETE,
};

struct DebouncedButton {
  uint8_t pin;
  bool lastReading;
  bool stableState;
  unsigned long lastChangeMs;

  void begin(uint8_t p) {
    pin = p;
    pinMode(pin, INPUT_PULLUP);
    lastReading = digitalRead(pin);
    stableState = lastReading;
    lastChangeMs = millis();
  }

  // Active-low button: returns the debounced "pressed" state.
  bool update() {
    bool reading = digitalRead(pin);
    if (reading != lastReading) {
      lastChangeMs = millis();
      lastReading = reading;
    }
    if (millis() - lastChangeMs > BUTTON_DEBOUNCE_MS) {
      stableState = reading;
    }
    return stableState == LOW;
  }
};

// The e-stop is read directly off the pin (see estopISR) rather than
// debounced: a spurious extra "pressed" edge just re-asserts a stop that's
// already safe, while debounce delay on a real stop would not be.
volatile bool estopFlag = false;

DebouncedButton testButton;
DebouncedButton skipButton;

SystemState state = STATE_NOT_TESTED;
uint8_t currentCue = 0;
unsigned long cueStartMs = 0;
uint16_t lastShownSecond = 0xFFFF;

void estopISR() {
  estopFlag = (digitalRead(PIN_ESTOP) == LOW);
}

void displayMessage(const char *line1, const char *line2 = "") {
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(line1);
  lcd.setCursor(0, 1);
  lcd.print(line2);
}

void displayShowStatus(uint8_t cueIndex, unsigned long elapsedMs) {
  const FireCue &cue = SHOW_CUES[cueIndex];
  uint16_t secondsLeft = (cue.durationMs > elapsedMs) ? (cue.durationMs - elapsedMs) / 1000 : 0;
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(cue.name);
  lcd.setCursor(0, 1);
  lcd.print(secondsLeft);
  lcd.print("s ");
  if (cueIndex + 1 < SHOW_CUE_COUNT) {
    lcd.print("Nxt:");
    lcd.print(SHOW_CUES[cueIndex + 1].name);
  } else {
    lcd.print("Last cue");
  }
}

// Runs the remote continuity test on the igniter box. Updates the display
// with the reason on failure (no link, or the first open channel found).
bool runContinuityTest() {
  linkSend(linkSerial, CMD_TEST_REQUEST, nullptr, 0);
  uint8_t cmd, len, payload[LINK_MAX_PAYLOAD] = {0};
  if (!linkReceive(linkSerial, LINK_RESPONSE_TIMEOUT_MS, &cmd, payload, &len) || cmd != CMD_TEST_RESULT) {
    displayMessage("TEST FAILED", "No igniter link");
    return false;
  }
  for (uint8_t i = 0; i < IGNITER_CHANNEL_COUNT; i++) {
    if (!(payload[i / 8] & (1 << (i % 8)))) {
      char line2[17];
      snprintf(line2, sizeof(line2), "Channel %d open", i);
      displayMessage("TEST FAILED", line2);
      return false;
    }
  }
  return true;
}

void sendEstopToIgniter() {
  linkSend(linkSerial, CMD_ESTOP, nullptr, 0);
}

void fireChannel(uint8_t channel) {
  uint8_t payload[1] = { channel };
  linkSend(linkSerial, CMD_FIRE, payload, 1);
}

void startShow(bool bypassed) {
  currentCue = 0;
  cueStartMs = millis();
  lastShownSecond = 0xFFFF;
  fireChannel(SHOW_CUES[0].channel);
  state = STATE_RUNNING;
  if (bypassed) {
    displayMessage("BYPASS MODE", SHOW_CUES[0].name);
  } else {
    displayShowStatus(0, 0);
  }
}

void advanceCue() {
  currentCue++;
  if (currentCue >= SHOW_CUE_COUNT) {
    state = STATE_SHOW_COMPLETE;
    displayMessage("SHOW COMPLETE", "Press TEST to reset");
    return;
  }
  cueStartMs = millis();
  lastShownSecond = 0xFFFF;
  fireChannel(SHOW_CUES[currentCue].channel);
  displayShowStatus(currentCue, 0);
}

void setup() {
  Serial.begin(9600);
  linkSerial.begin(LINK_BAUD_RATE);
  pinMode(PIN_ESTOP, INPUT_PULLUP);
  testButton.begin(PIN_TEST_BUTTON);
  skipButton.begin(PIN_SKIP_BUTTON);
  lcd.begin(LCD_COLS, LCD_ROWS);

  estopFlag = (digitalRead(PIN_ESTOP) == LOW);
  attachInterrupt(digitalPinToInterrupt(PIN_ESTOP), estopISR, CHANGE);

  if (estopFlag) {
    state = STATE_ESTOPPED;
    displayMessage("E-STOP ACTIVE", "Release to reset");
  } else {
    state = STATE_NOT_TESTED;
    displayMessage("Ready to test", "Press TEST");
  }
}

void loop() {
  bool testHeld = testButton.update();
  bool skipHeld = skipButton.update();
  static bool testWasHeld = false, skipWasHeld = false;
  static unsigned long testPressedAtMs = 0, skipPressedAtMs = 0;
  static bool testConsumed = false, skipConsumed = false;

  bool testEdge = testHeld && !testWasHeld;
  bool skipEdge = skipHeld && !skipWasHeld;
  if (testEdge) testPressedAtMs = millis();
  if (skipEdge) skipPressedAtMs = millis();
  testWasHeld = testHeld;
  skipWasHeld = skipHeld;

  unsigned long pressGapMs = (testPressedAtMs > skipPressedAtMs)
      ? (testPressedAtMs - skipPressedAtMs)
      : (skipPressedAtMs - testPressedAtMs);
  bool bypassCombo = testHeld && skipHeld && pressGapMs <= BYPASS_WINDOW_MS;

  // The emergency stop overrides everything else, in every state, and must
  // be HIGH (released) before the program is allowed to start.
  if (estopFlag) {
    if (state != STATE_ESTOPPED) {
      sendEstopToIgniter();
      state = STATE_ESTOPPED;
      displayMessage("E-STOP ACTIVE", "Release to reset");
    }
    return;
  }
  if (state == STATE_ESTOPPED) {
    // A safety stop invalidates any prior continuity test; require a fresh
    // test (or bypass) before the program can run again.
    state = STATE_NOT_TESTED;
    displayMessage("Ready to test", "Press TEST");
  }

  switch (state) {
    case STATE_NOT_TESTED:
    case STATE_TEST_FAILED:
    case STATE_SHOW_COMPLETE:
      if (bypassCombo && !testConsumed && !skipConsumed) {
        testConsumed = skipConsumed = true;
        startShow(/*bypassed=*/true);
      } else if (testEdge && !skipHeld) {
        testConsumed = true;
        displayMessage("Testing...", "");
        if (runContinuityTest()) {
          startShow(/*bypassed=*/false);
        } else {
          state = STATE_TEST_FAILED;
        }
      }
      break;

    case STATE_RUNNING: {
      unsigned long elapsed = millis() - cueStartMs;
      bool skipRequested = skipEdge && !testHeld;
      if (skipRequested || elapsed >= SHOW_CUES[currentCue].durationMs) {
        advanceCue();
      } else {
        uint16_t secondsLeft = (SHOW_CUES[currentCue].durationMs - elapsed) / 1000;
        if (secondsLeft != lastShownSecond) {
          lastShownSecond = secondsLeft;
          displayShowStatus(currentCue, elapsed);
        }
      }
      break;
    }

    default:
      break;
  }

  if (!testHeld) testConsumed = false;
  if (!skipHeld) skipConsumed = false;
}
