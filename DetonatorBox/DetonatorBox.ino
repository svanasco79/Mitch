// This protocol's frames are small (max ~20 bytes), well under SoftwareSerial's
// default 64-byte RX buffer — no need for the old system's _SS_MAX_RX_BUFF
// override, which existed only to fit its large CSV-style test replies.
#include <Arduino.h>
#include <SoftwareSerial.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_NeoPixel.h>
#include "config.h"
#include "protocol.h"
#include "show_cues.h"

// The Detonator Box is a thin client: it forwards raw button/gesture events
// to the Ignitor Box and renders whatever status the Ignitor last reported.
// It never decides show logic itself.

SoftwareSerial linkSerial(PIN_RS485_RX, PIN_RS485_TX);
Adafruit_SSD1306 oled(OLED_WIDTH, OLED_HEIGHT, &Wire, OLED_RESET_PIN);
Adafruit_NeoPixel strip(NEOPIXEL_COUNT, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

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

DebouncedButton skipButton, testButton, startButton;

StatusPayload lastStatus = { IGN_NOT_TESTED, 0, 0, 0xFF, 0, 0xFF, 0xFF };
bool haveStatus = false;
unsigned long lastStatusReceivedMs = 0;

bool isLinkStale() {
  return !haveStatus || (millis() - lastStatusReceivedMs > LINK_STATUS_TIMEOUT_MS);
}

void drawLine(int16_t y, const char *text) {
  oled.setCursor(0, y);
  oled.print(text);
}

// The ready-switch reading here is read fresh by the caller and takes
// priority over anything the Ignitor last reported, since that report can
// lag behind an RS485 round trip — see the hardware reference's note that
// this board's own switch reading is for "immediate local feedback only".
void updateDisplay(bool locallyArmed) {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);

  if (!locallyArmed) {
    drawLine(0, "** NOT READY **");
    drawLine(16, "Ready switch is off");
  } else if (isLinkStale()) {
    drawLine(0, "NO IGNITOR LINK");
    drawLine(16, "Check RS485 wiring");
  } else {
    switch (lastStatus.state) {
      case IGN_ESTOPPED:
        drawLine(0, "IGNITOR E-STOPPED");
        break;

      case IGN_NOT_TESTED:
        drawLine(0, "Ready to test");
        drawLine(16, "Press TEST");
        break;

      case IGN_TESTING: {
        drawLine(0, "Testing...");
        char line[24];
        snprintf(line, sizeof(line), "Relay %d of %d",
                 lastStatus.testProgressRelayIndex + 1, RELAY_COUNT);
        drawLine(16, line);
        break;
      }

      case IGN_TEST_FAILED: {
        drawLine(0, "TEST FAILED");
        char line[24];
        snprintf(line, sizeof(line), "Relay %d open", lastStatus.firstFailedRelayNumber);
        drawLine(16, line);
        break;
      }

      case IGN_READY:
        drawLine(0, lastStatus.bypassed ? "BYPASS MODE" : "TEST PASSED");
        drawLine(16, "Press START");
        break;

      case IGN_RUNNING: {
        uint8_t cue = lastStatus.cueIndex;
        if (cue < SHOW_CUE_COUNT) {
          drawLine(0, SHOW_CUES[cue].name);
          char line[24];
          snprintf(line, sizeof(line), "%us left", lastStatus.secondsLeft);
          drawLine(16, line);
          if (cue + 1 < SHOW_CUE_COUNT) {
            char next[32];
            snprintf(next, sizeof(next), "Next: %s", SHOW_CUES[cue + 1].name);
            drawLine(32, next);
          } else {
            drawLine(32, "Last cue");
          }
        }
        break;
      }

      case IGN_SHOW_COMPLETE:
        drawLine(0, "SHOW COMPLETE");
        drawLine(16, "Press TEST to reset");
        break;

      default:
        break;
    }
  }

  oled.display();
}

// Decorative countdown "fuse": lit fraction of the strip mirrors the time
// remaining in the current cue. Throttled — see NEOPIXEL_UPDATE_INTERVAL_MS.
void updateNeoPixel(bool locallyArmed) {
  uint16_t litCount = 0;
  if (locallyArmed && !isLinkStale() && lastStatus.state == IGN_RUNNING &&
      lastStatus.cueIndex < SHOW_CUE_COUNT) {
    uint32_t totalSeconds = SHOW_CUES[lastStatus.cueIndex].burnMs / 1000;
    if (totalSeconds > 0) {
      litCount = (uint32_t)NEOPIXEL_COUNT * lastStatus.secondsLeft / totalSeconds;
    }
  }

  for (uint16_t i = 0; i < NEOPIXEL_COUNT; i++) {
    strip.setPixelColor(i, i < litCount ? strip.Color(255, 60, 0) : 0);
  }
  strip.show();
}

void setup() {
  Serial.begin(USB_DEBUG_BAUD);
  pinMode(PIN_RS485_EN, OUTPUT);
  digitalWrite(PIN_RS485_EN, LOW); // idle = receive
  linkSerial.begin(LINK_BAUD_RATE);

  skipButton.begin(PIN_SKIP_BUTTON);
  testButton.begin(PIN_TEST_BUTTON);
  startButton.begin(PIN_START_BUTTON);
  pinMode(PIN_READY_SWITCH, INPUT);

  Wire.begin();
  Wire.setClock(OLED_I2C_CLOCK_HZ);
  oled.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDRESS);
  oled.clearDisplay();
  oled.display();

  strip.begin();
  strip.clear();
  strip.show();
}

void loop() {
  bool skipHeld = skipButton.update();
  bool testHeld = testButton.update();
  bool startHeld = startButton.update();
  static bool skipWasHeld = false, testWasHeld = false, startWasHeld = false;
  static unsigned long skipPressedAtMs = 0, testPressedAtMs = 0;
  static bool bypassConsumed = false;

  bool skipEdge = skipHeld && !skipWasHeld;
  bool testEdge = testHeld && !testWasHeld;
  bool startEdge = startHeld && !startWasHeld;
  if (skipEdge) skipPressedAtMs = millis();
  if (testEdge) testPressedAtMs = millis();
  skipWasHeld = skipHeld;
  testWasHeld = testHeld;
  startWasHeld = startHeld;

  unsigned long pressGapMs = (skipPressedAtMs > testPressedAtMs)
      ? (skipPressedAtMs - testPressedAtMs)
      : (testPressedAtMs - skipPressedAtMs);
  bool bypassCombo = skipHeld && testHeld && pressGapMs <= BYPASS_WINDOW_MS;

  if (bypassCombo && !bypassConsumed) {
    bypassConsumed = true;
    linkSend(linkSerial, PIN_RS485_EN, CMD_BTN_BYPASS_TEST, nullptr, 0);
  } else if (testEdge && !skipHeld) {
    linkSend(linkSerial, PIN_RS485_EN, CMD_BTN_TEST, nullptr, 0);
  } else if (skipEdge && !testHeld) {
    linkSend(linkSerial, PIN_RS485_EN, CMD_BTN_SKIP, nullptr, 0);
  }
  if (!skipHeld && !testHeld) bypassConsumed = false;

  if (startEdge) {
    linkSend(linkSerial, PIN_RS485_EN, CMD_BTN_START, nullptr, 0);
  }

  if (linkSerial.available()) {
    uint8_t cmd, len, payload[LINK_MAX_PAYLOAD];
    if (linkReceive(linkSerial, 30, &cmd, payload, &len) && cmd == CMD_STATUS) {
      decodeStatusPayload(payload, lastStatus);
      haveStatus = true;
      lastStatusReceivedMs = millis();
    }
  }

  bool locallyArmed = digitalRead(PIN_READY_SWITCH) == HIGH;

  static unsigned long lastOledUpdateMs = 0;
  if (millis() - lastOledUpdateMs >= OLED_UPDATE_INTERVAL_MS) {
    lastOledUpdateMs = millis();
    updateDisplay(locallyArmed);
  }

  static unsigned long lastNeoPixelUpdateMs = 0;
  if (millis() - lastNeoPixelUpdateMs >= NEOPIXEL_UPDATE_INTERVAL_MS) {
    lastNeoPixelUpdateMs = millis();
    updateNeoPixel(locallyArmed);
  }
}
