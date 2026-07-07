#include <Arduino.h>
#include <SoftwareSerial.h>
#include <string.h>
#include "config.h"
#include "protocol.h"

SoftwareSerial linkSerial(PIN_LINK_RX, PIN_LINK_TX);

// Read directly off the pin in the ISR rather than debounced — see the
// detonator box firmware for why an e-stop skips debouncing.
volatile bool estopFlag = false;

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

DebouncedButton localTestButton;
bool testWasHeld = false;

void allRelaysOff() {
  for (uint8_t ch = 0; ch < IGNITER_CHANNEL_COUNT; ch++) {
    digitalWrite(RELAY_PINS[ch], RELAY_OFF_LEVEL);
  }
}

// Kept minimal and ISR-safe: only digitalWrite calls, no blocking or
// communication, so the outputs go safe immediately no matter what the
// main loop is doing (including mid fire-pulse).
void estopISR() {
  estopFlag = (digitalRead(PIN_ESTOP) == LOW);
  if (estopFlag) allRelaysOff();
}

void setStatusLeds(bool estopped, bool fault) {
  digitalWrite(PIN_LED_ALL_PASS, (!estopped && !fault) ? HIGH : LOW);
  digitalWrite(PIN_LED_FAULT, (!estopped && fault) ? HIGH : LOW);
}

bool runLocalContinuityTest(uint8_t *bitmapOut) {
  memset(bitmapOut, 0, CONTINUITY_BITMAP_BYTES);
  bool allPass = true;
  for (uint8_t ch = 0; ch < IGNITER_CHANNEL_COUNT; ch++) {
    bool ok = digitalRead(CONTINUITY_SENSE_PINS[ch]) == HIGH;
    if (ok) {
      bitmapOut[ch / 8] |= (1 << (ch % 8));
    } else {
      allPass = false;
    }
  }
  return allPass;
}

void reportContinuityResult(const uint8_t *bitmap) {
  linkSend(linkSerial, CMD_TEST_RESULT, bitmap, CONTINUITY_BITMAP_BYTES);
}

void fireChannel(uint8_t channel) {
  if (channel >= IGNITER_CHANNEL_COUNT || estopFlag) return;
  digitalWrite(RELAY_PINS[channel], RELAY_ON_LEVEL);
  delay(FIRE_PULSE_MS);
  digitalWrite(RELAY_PINS[channel], RELAY_OFF_LEVEL);
}

void handleLinkCommand(uint8_t cmd, const uint8_t *payload, uint8_t len) {
  switch (cmd) {
    case CMD_TEST_REQUEST: {
      uint8_t bitmap[CONTINUITY_BITMAP_BYTES];
      bool allPass = runLocalContinuityTest(bitmap);
      setStatusLeds(false, !allPass);
      linkSend(linkSerial, CMD_TEST_RESULT, bitmap, CONTINUITY_BITMAP_BYTES);
      break;
    }
    case CMD_FIRE: {
      if (len < 1) break;
      uint8_t channel = payload[0];
      fireChannel(channel);
      linkSend(linkSerial, CMD_FIRE_ACK, &channel, 1);
      break;
    }
    case CMD_ESTOP:
      allRelaysOff();
      linkSend(linkSerial, CMD_ESTOP_ACK, nullptr, 0);
      break;
    default:
      break;
  }
}

void setup() {
  Serial.begin(9600);
  linkSerial.begin(LINK_BAUD_RATE);

  for (uint8_t ch = 0; ch < IGNITER_CHANNEL_COUNT; ch++) {
    pinMode(RELAY_PINS[ch], OUTPUT);
    digitalWrite(RELAY_PINS[ch], RELAY_OFF_LEVEL);
    pinMode(CONTINUITY_SENSE_PINS[ch], INPUT);
  }
  pinMode(PIN_LED_ALL_PASS, OUTPUT);
  pinMode(PIN_LED_FAULT, OUTPUT);
  pinMode(PIN_ESTOP, INPUT_PULLUP);
  localTestButton.begin(PIN_LOCAL_TEST_BUTTON);

  estopFlag = (digitalRead(PIN_ESTOP) == LOW);
  attachInterrupt(digitalPinToInterrupt(PIN_ESTOP), estopISR, CHANGE);
  setStatusLeds(estopFlag, false);
}

void loop() {
  bool testHeld = localTestButton.update();
  bool testEdge = testHeld && !testWasHeld;
  testWasHeld = testHeld;

  if (estopFlag) {
    setStatusLeds(true, false);
    return;
  }

  // Local continuity test: lets a technician confirm fuse/igniter
  // connections on this box alone, with no detonator box attached.
  if (testEdge) {
    uint8_t bitmap[CONTINUITY_BITMAP_BYTES];
    bool allPass = runLocalContinuityTest(bitmap);
    setStatusLeds(false, !allPass);
    reportContinuityResult(bitmap);
  }

  if (linkSerial.available()) {
    uint8_t cmd, len, payload[LINK_MAX_PAYLOAD];
    if (linkReceive(linkSerial, LINK_RESPONSE_TIMEOUT_MS, &cmd, payload, &len)) {
      handleLinkCommand(cmd, payload, len);
    }
  }
}
