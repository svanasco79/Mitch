#pragma once

// Duplicated identically in DetonatorBox/ and IgniterBox/ — keep both in sync.
//
// RS485 half-duplex link between the two boards. Both sides must drive
// their transceiver's direction pin HIGH to transmit and LOW (the idle /
// listening level) otherwise — linkSend() below handles that toggle.
//
// The Ignitor Box (Mega) is authoritative for all safety-relevant state:
// continuity testing, cue timing, and firing. The Detonator Box (Mini) is a
// thin client — it only ever sends raw button/gesture events and renders
// whatever status the Ignitor last reported.

#include <Arduino.h>
#include <string.h>

#define LINK_BAUD_RATE 9600
#define LINK_START_BYTE 0xAA
#define LINK_MAX_PAYLOAD 16
#define LINK_STATUS_INTERVAL_MS 300  // how often the Ignitor broadcasts CMD_STATUS
#define LINK_STATUS_TIMEOUT_MS 1500  // Detonator shows "NO LINK" if nothing arrives within this

// Physical relay numbering, from the hardware reference: 18 relays, numbered
// 3-20 (not 0-17) for historical reasons. Both boards need this fact: the
// Ignitor to index its relay pin array, the Detonator to render "relay N".
#define RELAY_COUNT 18
#define RELAY_NUMBER_BASE 3

enum LinkCommand : uint8_t {
  // Detonator -> Ignitor: raw button/gesture events.
  CMD_BTN_SKIP        = 0x11,
  CMD_BTN_TEST        = 0x12,
  CMD_BTN_START       = 0x13,
  CMD_BTN_BYPASS_TEST = 0x14, // Skip+Test held together on the Detonator

  // Ignitor -> Detonator: authoritative status broadcast, sent on a timer
  // regardless of whether anything changed — a lost or corrupted packet is
  // fine, since a fresh one follows shortly (see the NeoPixel/RS485 gotcha
  // in the hardware reference).
  CMD_STATUS = 0x21,
};

enum IgnitorState : uint8_t {
  IGN_ESTOPPED      = 0,
  IGN_NOT_TESTED    = 1,
  IGN_TESTING       = 2,
  IGN_TEST_FAILED   = 3,
  IGN_READY         = 4,
  IGN_RUNNING       = 5,
  IGN_SHOW_COMPLETE = 6,
};

// CMD_STATUS payload (8 bytes, encode/decode below):
//   state, armed, bypassed, cueIndex, secondsLeft (u16 LE),
//   testProgressRelayIndex, firstFailedRelayNumber
struct StatusPayload {
  uint8_t state;
  uint8_t armed;
  uint8_t bypassed;
  uint8_t cueIndex;                 // 0xFF if no cue is current
  uint16_t secondsLeft;
  uint8_t testProgressRelayIndex;   // 0xFF if not currently testing
  uint8_t firstFailedRelayNumber;   // 0xFF if none; else the relay's actual number (3-20)
};

inline uint8_t linkChecksum(uint8_t cmd, uint8_t len, const uint8_t *payload) {
  uint8_t sum = cmd ^ len;
  for (uint8_t i = 0; i < len; i++) sum ^= payload[i];
  return sum;
}

inline void linkSend(Stream &port, uint8_t enPin, uint8_t cmd, const uint8_t *payload, uint8_t len) {
  uint8_t checksum = linkChecksum(cmd, len, payload);
  digitalWrite(enPin, HIGH);
  port.write(LINK_START_BYTE);
  port.write(cmd);
  port.write(len);
  if (len > 0) port.write(payload, len);
  port.write(checksum);
  port.flush();
  digitalWrite(enPin, LOW);
}

inline void encodeStatusPayload(const StatusPayload &status, uint8_t *out) {
  out[0] = status.state;
  out[1] = status.armed;
  out[2] = status.bypassed;
  out[3] = status.cueIndex;
  out[4] = status.secondsLeft & 0xFF;
  out[5] = (status.secondsLeft >> 8) & 0xFF;
  out[6] = status.testProgressRelayIndex;
  out[7] = status.firstFailedRelayNumber;
}

inline void decodeStatusPayload(const uint8_t *in, StatusPayload &status) {
  status.state = in[0];
  status.armed = in[1];
  status.bypassed = in[2];
  status.cueIndex = in[3];
  status.secondsLeft = (uint16_t)in[4] | ((uint16_t)in[5] << 8);
  status.testProgressRelayIndex = in[6];
  status.firstFailedRelayNumber = in[7];
}

// Blocks up to timeoutMs waiting for one valid packet. Returns true if one was parsed.
inline bool linkReceive(Stream &port, unsigned long timeoutMs, uint8_t *cmd, uint8_t *payload, uint8_t *len) {
  unsigned long start = millis();
  auto waitForByte = [&]() -> bool {
    while (!port.available()) {
      if (millis() - start >= timeoutMs) return false;
    }
    return true;
  };

  while (millis() - start < timeoutMs) {
    if (!port.available()) continue;
    if (port.read() != LINK_START_BYTE) continue;

    if (!waitForByte()) return false;
    uint8_t recvCmd = port.read();

    if (!waitForByte()) return false;
    uint8_t recvLen = port.read();
    if (recvLen > LINK_MAX_PAYLOAD) continue; // corrupt frame, resync on next start byte

    uint8_t buf[LINK_MAX_PAYLOAD];
    for (uint8_t i = 0; i < recvLen; i++) {
      if (!waitForByte()) return false;
      buf[i] = port.read();
    }

    if (!waitForByte()) return false;
    uint8_t recvChecksum = port.read();

    if (recvChecksum == linkChecksum(recvCmd, recvLen, buf)) {
      *cmd = recvCmd;
      *len = recvLen;
      memcpy(payload, buf, recvLen);
      return true;
    }
    // checksum mismatch: keep scanning for the next start byte
  }
  return false;
}
