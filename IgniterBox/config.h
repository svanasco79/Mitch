#pragma once

#include <Arduino.h>
#include "protocol.h"

// ---- Pin assignments — update to match actual wiring ----
#define PIN_ESTOP             2   // active-low, wired directly into this box too (see README safety note)
#define PIN_LOCAL_TEST_BUTTON 3   // active-low, INPUT_PULLUP — runs continuity test on this box alone
#define PIN_LED_ALL_PASS      4
#define PIN_LED_FAULT         5
#define PIN_LINK_RX           10  // SoftwareSerial link to the detonator box
#define PIN_LINK_TX           11

#define BUTTON_DEBOUNCE_MS 50

// Most relay modules (e.g. Songle-style boards) are active-low.
#define RELAY_ACTIVE_LOW true
#define RELAY_ON_LEVEL  (RELAY_ACTIVE_LOW ? LOW  : HIGH)
#define RELAY_OFF_LEVEL (RELAY_ACTIVE_LOW ? HIGH : LOW)

// How long a relay stays energized to fire an igniter.
#define FIRE_PULSE_MS 1000

// Placeholder pin maps — adjust to match actual wiring and IGNITER_CHANNEL_COUNT.
static const uint8_t RELAY_PINS[IGNITER_CHANNEL_COUNT] = {
  22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37
};
// External sense circuitry is expected to apply a safe, non-firing test
// current and present a simple HIGH = continuous / LOW = open reading here.
static const uint8_t CONTINUITY_SENSE_PINS[IGNITER_CHANNEL_COUNT] = {
  38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53
};
