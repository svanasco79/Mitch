# Mitch — Firework Detonator & Igniter Box Control System

Firmware for a two-box pyrotechnic firing control system:

- **Detonator box** — operator controls: master power, emergency stop, TEST
  button, SKIP button, and an LCD status display.
- **Igniter box** — the relay bank that fires each igniter channel, with its
  own local continuity-test button and pass/fault LEDs, connected to the
  detonator box over a serial link.

## Assumptions made building this from scratch

This repository started empty with only a plain-text system description, so
the following implementation choices were made and are easy to change later:

- **Toolchain:** plain Arduino IDE sketches — `DetonatorBox/DetonatorBox.ino`
  and `IgniterBox/IgniterBox.ino`. Each sketch folder is self-contained
  (`config.h` + a local copy of `protocol.h` alongside the `.ino`), since the
  Arduino IDE doesn't support shared headers living outside the sketch
  folder. **The two `protocol.h` copies must be kept identical** — if you
  change one, copy it over the other.
- **Boards:** `DetonatorBox` targets an Arduino Uno; `IgniterBox` targets a
  Mega (16 relay pins + 16 sense pins need more I/O than a Uno has). Pick the
  matching board in Tools → Board for each sketch.
- **Display:** a 16x2 parallel HD44780 LCD via the Arduino IDE's built-in
  `LiquidCrystal` library (already bundled, no library install needed).
- **Channel count:** 16, set by `IGNITER_CHANNEL_COUNT` in `protocol.h`. Must
  match in both sketches' copies.
- **Box link:** a simple framed serial protocol over the built-in
  `SoftwareSerial` library (`START, CMD, LEN, PAYLOAD, XOR-CHECKSUM`),
  defined in `protocol.h`.
- All pin numbers in each sketch's `config.h` are placeholders — update them
  to match actual wiring.

## Behavior

- **Master power** powers the whole system; it's upstream of both
  microcontrollers and isn't something firmware controls.
- **Emergency stop** is active-low (pressed = LOW). Both boxes watch it via
  a pin-change interrupt so it takes effect immediately, even mid fire-pulse
  on the igniter box. While asserted, all relay outputs are forced off and
  the program halts; a fresh continuity test (or the bypass combo) is
  required to resume once it's released. The e-stop pin must read HIGH for
  the firework program to be allowed to start at all.
- **TEST button** on the detonator box runs a continuity check across every
  igniter channel on the igniter box and reports pass/fail before allowing
  the show to start. The **igniter box also has its own local TEST button**
  that runs the same check standalone (no detonator box needed) — useful
  when confirming fuse connections during setup — and shows the result on
  its ALL-PASS / FAULT LEDs.
- **SKIP button** advances the running show to the next fire cue immediately
  instead of waiting for the current cue's timer to elapse.
- **LCD** shows the current cue's name and time remaining, plus the name of
  the next cue.
- **Start gating:** the show does not start until the continuity test has
  been run and every channel passes — *unless* TEST and SKIP are pressed
  together, which bypasses the test requirement (the display flags
  `BYPASS MODE` for the whole show in that case). The e-stop-must-be-HIGH
  rule is never bypassable.

## Protocol (`protocol.h`, duplicated in both sketch folders)

| Command | Direction | Payload | Meaning |
|---|---|---|---|
| `CMD_TEST_REQUEST` | detonator → igniter | — | run continuity test on all channels |
| `CMD_TEST_RESULT` | igniter → detonator | continuity bitmap | 1 bit per channel, 1 = continuous |
| `CMD_FIRE` | detonator → igniter | channel index | pulse that channel's relay for `FIRE_PULSE_MS` |
| `CMD_FIRE_ACK` | igniter → detonator | channel index | fire pulse completed |
| `CMD_ESTOP` | detonator → igniter | — | cut all outputs immediately |
| `CMD_ESTOP_ACK` | igniter → detonator | — | acknowledged |

## Safety notes (read before wiring to real igniters)

- **The e-stop should also cut firing power at the hardware level** (e.g. a
  contactor/relay in series with the igniter supply rail), not rely solely
  on this firmware. The software path here is a second layer, not the
  primary safety cutoff.
- **Bench-test with dummy loads** (LEDs/resistors in place of igniters)
  before connecting anything live.
- **Continuity sensing pins** (`CONTINUITY_SENSE_PINS`) assume external
  circuitry supplies a safe, current-limited, non-firing test signal — the
  firmware only reads the resulting HIGH/LOW; it does not itself limit
  current.
- Follow local fire-safety regulations and involve a licensed pyrotechnician
  for any real-world deployment.

## Loading into the Arduino IDE

1. Open `DetonatorBox/DetonatorBox.ino` in the Arduino IDE. It'll show
   `config.h` and `protocol.h` as extra tabs alongside the main sketch —
   that's normal, they compile together automatically.
2. Tools → Board → select **Arduino Uno** (or whatever board you're using
   for the controller). Tools → Port → select the connected board's port.
3. Click Upload.
4. Open `IgniterBox/IgniterBox.ino` as a separate sketch window, select
   **Arduino Mega 2560** (or your board) and its port, and upload the same
   way.

No external libraries need installing — `LiquidCrystal` and
`SoftwareSerial` both ship with the Arduino IDE.
