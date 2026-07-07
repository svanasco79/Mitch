#pragma once

#include <stdint.h>

// Duplicated identically in DetonatorBox/ and IgniterBox/ — keep both in
// sync. relayNumber matches the physical numbering in the hardware
// reference (3-20, not a 0-based index).
struct FireCue {
  const char *name;
  uint8_t relayNumber;
  uint16_t burnMs; // how long this cue is "current" before auto-advancing
};

// Example show — replace with the actual firing sequence.
static const FireCue SHOW_CUES[] = {
  { "Opening Burst",   3,  5000 },
  { "Center Fountain", 4,  8000 },
  { "Left Salute",     5,  4000 },
  { "Right Salute",    6,  4000 },
  { "Finale",          7, 10000 },
};
static const uint8_t SHOW_CUE_COUNT = sizeof(SHOW_CUES) / sizeof(SHOW_CUES[0]);
