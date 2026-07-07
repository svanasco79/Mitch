# Mitch — Firework Detonator & Ignitor Box Control System

Firmware for a two-board pyrotechnic firing control system, linked by RS485:

- **Detonator Box** (Arduino Mini/Uno-compatible) — the operator console: a
  Check/Test button, a Skip button, a Start button, a Ready/E-stop switch,
  an OLED status display, and a long NeoPixel strip for a decorative
  "fuse" countdown animation. **It is a thin client** — it only forwards
  raw button/gesture events over the link and renders whatever status the
  Ignitor Box last reported. It makes no safety-relevant decisions itself.
- **Ignitor Box** (Arduino Mega 2560) — the authoritative controller: owns
  the relay bank, continuity testing, cue timing, and every firing
  decision. It also has its own direct reading of the Ready/E-stop switch,
  independent of anything the Detonator Box tells it.

## Reconciling the plain-English spec with the hardware reference

This firmware was built in two passes. The first pass implemented the
system from a plain-English description (master power, an active-low
e-stop, a Test button, a Skip button, an LCD, and a Skip+Test bypass
combo) with placeholder hardware. A subsequent hardware reference document
— reflecting an actual, previously-built version of this system — added
real pin assignments, electrical constants, and several facts that changed
the design:

- **A Start button exists** that the plain-English spec didn't mention.
  Reconciled as: the continuity-test gate (pass, or the Skip+Test bypass)
  moves the system to **READY**, but the show only actually begins on a
  separate **Start** button press. Skip+Test no longer auto-starts the
  show by itself — it only clears the test requirement.
- **The Ignitor Box (Mega) must own all safety-relevant logic**, per the
  hardware reference's explicit instruction — this flips the first pass's
  architecture, where the Detonator Box owned the cue list and issued fire
  commands. Cue timing, the cue list, continuity testing, and firing all
  moved to the Ignitor Box; the Detonator Box was rewritten as a thin
  client.
- **The "e-stop" is a Ready/E-stop toggle switch** (HIGH = armed), not a
  momentary button — functionally consistent with the original "must be
  HIGH to start" requirement, just wired as a 3-way toggle switch reaching
  both boards plus a hardware cutoff (see Safety, below), rather than a
  single momentary switch into one board.
- **Continuity sensing is a single shared analog circuit**, tested one
  relay at a time (settle, then sample for a fixed window), not a
  per-channel digital sense pin read in parallel. A full 18-relay test
  takes roughly a minute; the Detonator Box's OLED shows test progress
  ("Relay N of 18") since it isn't instantaneous.
- **Relay pins are driven active-HIGH** (confirmed SSRs), not active-low
  as the first pass assumed for generic relay modules.
- **Fire pulses and relay numbering constraints**: relays stay energized
  for a fixed pulse duration and must release on their own (a non-blocking
  "pulse and auto-release" mechanism, not a blocking `delay()`), and relay
  identifiers use `uint8_t` throughout so all 18 relays (numbered 3-20) are
  addressable — the hardware reference flagged the original system's
  single-`char` relay ID as a real constraint worth fixing in a rebuild.

## Pin assignments

### Detonator Box (Arduino Mini/Uno-compatible)

| Pin | Function |
|---|---|
| 2 | RS485_RX (SoftwareSerial) |
| 3 | RS485_TX (SoftwareSerial) |
| 4 | RS485_EN (direction control — HIGH to transmit, LOW to receive) |
| 8 | NeoPixel data line |
| 9 | Skip button |
| 10 | Check/Test button |
| 11 | Start button |
| 12 | Ready/E-stop switch — **local display feedback only, not authoritative** |
| A4/A5 (board's SDA/SCL) | I2C to the OLED |

### Ignitor Box (Arduino Mega 2560)

| Pin | Function |
|---|---|
| 6 | RELAY_FIRE — pulsed alongside whichever numbered relay fires |
| 7 | RELAY_CONT — engages the continuity-sense measurement circuit |
| A1 | SENSE — analog continuity reading |
| 13 (`LED_BUILTIN`) | lit while a continuity sample currently reads "continuous" |
| 18 (TX1) / 19 (RX1) | hardware `Serial1`, used for RS485 |
| 4 | RS485_EN (same role as on the Detonator Box) |
| 22 | Ready/E-stop switch — **authoritative**. Note: pin 22 is not one of the Mega's interrupt-capable pins (only 2, 3, 18-21 are), so it's read by polling every loop iteration rather than via `attachInterrupt` |
| 26-43 | the 18 numbered relay outputs, in order (relay numbers 3-20; index 0 = relay 3 = pin 26) |

RS485 baud rate: 9600. USB debug console baud rate on both boards: 115200.

## Behavior

- **Master power** powers the whole system; it's upstream of both
  microcontrollers, not something firmware controls.
- **Ready/E-stop switch**: HIGH = armed. The Ignitor Box's own reading of
  its pin is authoritative for firing logic; if it goes LOW at any time —
  including mid continuity-test or mid fire-pulse — the Ignitor forces all
  relay outputs off immediately and requires a fresh test (or bypass)
  before it will run again. The Detonator Box's own reading of its pin is
  for immediate local "NOT READY" display feedback only and is never
  relied on for anything safety-relevant.
- **Check/Test button** runs a continuity check across all 18 relays, one
  at a time (settle, then sample), taking roughly a minute end-to-end. The
  show cannot start until this passes (or is bypassed).
- **Skip+Test held together** bypasses the continuity-test requirement
  (moves straight to READY, flagged as bypassed) without actually starting
  the show — Start is still required.
- **Start button** begins the show once READY (tested-pass or bypassed)
  and armed.
- **Skip button** advances the running show to the next cue immediately.
- **OLED** shows current state, test progress, current cue + time left +
  next cue, or "NO IGNITOR LINK" if status hasn't arrived recently.
- **NeoPixel strip** lights a shrinking fraction of its length as a
  "burning fuse" countdown proportional to time left in the current cue.

## Protocol (`protocol.h`, duplicated in both sketch folders)

| Command | Direction | Payload | Meaning |
|---|---|---|---|
| `CMD_BTN_SKIP` | Detonator → Ignitor | — | Skip pressed |
| `CMD_BTN_TEST` | Detonator → Ignitor | — | Test pressed |
| `CMD_BTN_START` | Detonator → Ignitor | — | Start pressed |
| `CMD_BTN_BYPASS_TEST` | Detonator → Ignitor | — | Skip+Test held together |
| `CMD_STATUS` | Ignitor → Detonator | state, armed, bypassed, cue index, seconds left, test progress, first failed relay | broadcast every `LINK_STATUS_INTERVAL_MS`, whether or not anything changed |

Status is broadcast on a timer rather than only on change, and a lost or
corrupted packet is fine — a fresh one follows shortly — rather than
requiring reliable delivery, per the hardware reference's own lesson about
NeoPixel's `strip.show()` interfering with serial reception.

## Safety notes (read before wiring to real igniters)

- **The Ready/E-stop switch must reach three destinations**, per the
  hardware reference: the Ignitor's pin 22 (authoritative firing logic),
  the Detonator's pin 12 (local display feedback only), and **a true
  hardware cutoff** — the switch must physically gate power to the relay
  coils/SSR control inputs directly (in series with the supply feeding
  `RELAY_CONT`, `RELAY_FIRE`, and every numbered relay's drive circuit, or
  through a master contactor it controls), so it stops the system even if
  firmware on either board hangs or crashes. This is a wiring requirement,
  not something firmware alone can guarantee.
- **Bench-test with dummy loads** (LEDs/resistors in place of igniters)
  before connecting anything live.
- Follow local fire-safety regulations and involve a licensed pyrotechnician
  for any real-world deployment.

## Known hardware gotchas (from the hardware reference — worth knowing before debugging)

- A disconnected ground on the relay bank presents as "every relay fails
  continuity" — check ground continuity before suspecting firmware if
  every relay suddenly fails with no code/wiring changes.
- RS485 noise/corruption is real, observed behavior on this hardware, not
  theoretical — this is why the link protocol is checksummed. Physical
  improvements worth having regardless: twisted pair for the A/B pair,
  120Ω termination resistors at each bus end, idle-state bias resistors,
  and a solid shared ground between boards.
- A linear regulator fed a large input-to-output voltage drop (e.g. 11V
  into a Mega's 5V regulator) will sag under real current draw — this can
  look like a wiring or relay problem if you're only probing downstream of
  the regulator.
- A fired relay is held for `RELAY_PULSE_MS` (2 seconds) before it
  automatically de-energizes — if probing a fire with a multimeter, that's
  the window you have to catch it.

## Loading into the Arduino IDE

1. Open `DetonatorBox/DetonatorBox.ino`. Install **Adafruit SSD1306**,
   **Adafruit GFX Library**, and **Adafruit NeoPixel** via Sketch → Include
   Library → Manage Libraries (accept the dependency prompt for
   Adafruit BusIO if asked). `Wire` and `SoftwareSerial` ship built-in.
2. Tools → Board → select your Detonator board (Uno if using an
   Uno-compatible Mini), select the port, Upload.
3. Open `IgniterBox/IgniterBox.ino` as a separate sketch window. No extra
   libraries needed here.
4. Tools → Board → **Arduino Mega 2560**, select the port, Upload.

`config.h`, `protocol.h`, and `show_cues.h` show up as extra tabs alongside
each `.ino` — that's normal, they compile together with the sketch.
`protocol.h` and `show_cues.h` are duplicated in both sketch folders (the
Arduino IDE can't share headers outside a sketch folder); if you edit one
copy, copy it over the other so they stay in sync.
