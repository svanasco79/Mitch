#pragma once

#include <Arduino.h>
#include "protocol.h"

// ---- Pin assignments (Arduino Mega 2560, from the hardware reference) ----
#define PIN_RELAY_FIRE   6   // pulsed alongside whichever numbered relay fires
#define PIN_RELAY_CONT   7   // engages the continuity-sense measurement circuit
#define PIN_SENSE        A1  // analog continuity reading
#define PIN_READY_SWITCH 22  // authoritative arm/disarm input for this board's firing logic
#define PIN_RS485_EN     4   // direction control: HIGH = transmit, LOW = receive
// RS485 data uses the Mega's hardware Serial1 (TX1=18, RX1=19) — no pin
// #defines needed for those, just Serial1.begin(...).
// LED_BUILTIN (pin 13) lights while a continuity sample currently reads "continuous".

#define USB_DEBUG_BAUD 115200

// Confirmed via multimeter: these are solid-state relays (SSRs), driven HIGH to energize.
#define RELAY_ACTIVE HIGH

// 18 physical relays, numbered 3-20 (RELAY_COUNT / RELAY_NUMBER_BASE come from
// protocol.h since the Detonator needs those two facts as well).
static const uint8_t RELAY_PINS[RELAY_COUNT] = {
  26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43
};

#define SENSE_THRESHOLD 512    // analogRead() cutoff (0-1023) for "continuity present"
#define CONT_FRACTION 0.80f    // fraction of samples during the test window that must show
                               // continuity for a relay to count as PASS
#define TEST_MS 3000UL         // duration of the continuity sampling window per relay, ms
#define SETTLE_MS 150UL        // settle time after energizing, before sampling starts, ms
#define RELAY_PULSE_MS 2000UL  // how long a fired relay stays energized, ms
