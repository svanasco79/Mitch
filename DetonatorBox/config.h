#pragma once

#include <Arduino.h>

// ---- Pin assignments — update to match actual wiring ----
#define PIN_ESTOP        2   // active-low: LOW = e-stop pressed. Must be interrupt-capable.
#define PIN_TEST_BUTTON  3   // active-low, INPUT_PULLUP
#define PIN_SKIP_BUTTON  4   // active-low, INPUT_PULLUP
#define PIN_LINK_RX      10  // SoftwareSerial link to the igniter box
#define PIN_LINK_TX      11

// Parallel HD44780 LCD (Arduino core LiquidCrystal library, no extra deps)
#define LCD_RS 7
#define LCD_EN 8
#define LCD_D4 9
#define LCD_D5 12
#define LCD_D6 13
#define LCD_D7 A0
#define LCD_COLS 16
#define LCD_ROWS 2

#define BUTTON_DEBOUNCE_MS 50
// How close together TEST and SKIP must be pressed to count as the
// "bypass the continuity test" combo.
#define BYPASS_WINDOW_MS 150

// One entry per fire cue in the show. `channel` is the igniter channel
// (0-based) fired the instant this cue starts; `durationMs` is how long
// the cue runs before auto-advancing to the next one.
struct FireCue {
  const char *name;
  uint8_t channel;
  uint16_t durationMs;
};

// Example show — replace with the actual firing sequence.
static const FireCue SHOW_CUES[] = {
  { "Opening Burst",   0,  5000 },
  { "Center Fountain", 1,  8000 },
  { "Left Salute",     2,  4000 },
  { "Right Salute",    3,  4000 },
  { "Finale",          4, 10000 },
};
static const uint8_t SHOW_CUE_COUNT = sizeof(SHOW_CUES) / sizeof(SHOW_CUES[0]);
