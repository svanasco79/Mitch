#pragma once

#include <Arduino.h>

// ---- Pin assignments (Arduino Mini/Uno-compatible, from the hardware reference) ----
#define PIN_RS485_RX     2   // SoftwareSerial
#define PIN_RS485_TX     3   // SoftwareSerial
#define PIN_RS485_EN     4   // direction control: HIGH = transmit, LOW = receive
#define PIN_NEOPIXEL     8
#define PIN_SKIP_BUTTON  9
#define PIN_TEST_BUTTON  10  // "Check/Test"
#define PIN_START_BUTTON 11
#define PIN_READY_SWITCH 12  // local UI read only — NOT authoritative; the Ignitor's own
                             // reading of this switch is what actually gates firing
// Pin 13 (Test_LED) intentionally unused: present on the board historically
// but per the hardware reference may not be reliably wired to anything.

#define USB_DEBUG_BAUD 115200

// ---- OLED status display (Adafruit SSD1306, 128x64, I2C) ----
#define OLED_WIDTH 128
#define OLED_HEIGHT 64
#define OLED_RESET_PIN -1
#define OLED_I2C_ADDRESS 0x3C
#define OLED_I2C_CLOCK_HZ 400000UL  // drop to 100000 if your OLED/wiring can't hold Fast Mode
#define OLED_UPDATE_INTERVAL_MS 250 // a full redraw costs ~25ms at 400kHz; don't do it every loop

// ---- NeoPixel "fuse" strip ----
#define NEOPIXEL_COUNT 1050
#define NEOPIXEL_UPDATE_INTERVAL_MS 250 // strip.show() disables interrupts for ~30ms at this
                                        // LED count, so it's throttled, not called every loop

#define BUTTON_DEBOUNCE_MS 50
// How close together TEST and SKIP must be pressed to count as the
// "bypass the continuity test" combo.
#define BYPASS_WINDOW_MS 150
