#pragma once

// This file is duplicated in both DetonatorBox/ and IgniterBox/ so each
// sketch is self-contained for the Arduino IDE. Keep both copies identical.

#include <Arduino.h>
#include <string.h>

// Shared between the detonator box and the igniter box firmware.
// Both boards must be built with the same IGNITER_CHANNEL_COUNT.
#define IGNITER_CHANNEL_COUNT 16
#define CONTINUITY_BITMAP_BYTES ((IGNITER_CHANNEL_COUNT + 7) / 8)

#define LINK_BAUD_RATE 9600
#define LINK_START_BYTE 0xAA
#define LINK_MAX_PAYLOAD 8
#define LINK_RESPONSE_TIMEOUT_MS 500

enum LinkCommand : uint8_t {
  CMD_TEST_REQUEST = 0x01,  // detonator -> igniter: run continuity test on all channels
  CMD_TEST_RESULT  = 0x02,  // igniter -> detonator: payload = continuity bitmap, 1 bit/channel
  CMD_FIRE         = 0x03,  // detonator -> igniter: payload[0] = channel index to fire
  CMD_FIRE_ACK     = 0x04,  // igniter -> detonator: payload[0] = channel index fired
  CMD_ESTOP        = 0x05,  // detonator -> igniter: cut all outputs immediately
  CMD_ESTOP_ACK    = 0x06,  // igniter -> detonator
};

inline uint8_t linkChecksum(uint8_t cmd, uint8_t len, const uint8_t *payload) {
  uint8_t sum = cmd ^ len;
  for (uint8_t i = 0; i < len; i++) sum ^= payload[i];
  return sum;
}

inline void linkSend(Stream &port, uint8_t cmd, const uint8_t *payload, uint8_t len) {
  uint8_t checksum = linkChecksum(cmd, len, payload);
  port.write(LINK_START_BYTE);
  port.write(cmd);
  port.write(len);
  if (len > 0) port.write(payload, len);
  port.write(checksum);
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
