# Vehicle Tracker — ESP32 + GPS + GSM

[![Host tests](https://github.com/aigichana/vehicle-tracker/actions/workflows/host-tests.yml/badge.svg)](https://github.com/aigichana/vehicle-tracker/actions/workflows/host-tests.yml)

Sends the vehicle's location by SMS, alerts the owner when it leaves an area,
speeds, or is started or towed while parked, and can immobilize it, safely.
It works with any phone, including basic feature phones.

| Part | Status |
|---|---|
| Tracker logic (GPS parsing, geofence, immobilizer, alerts, SMS commands) | Done and unit-tested |
| GSM modem driver (SIM800-class) | Done and unit-tested |
| ESP32 application (FreeRTOS tasks, GPS UART, flash storage) | Next |

## The immobilizer never cuts a moving engine

`IMMOB <pin>` does not switch the relay immediately. It sets the immobilizer
to *pending*, and the relay engages only when that is safe:

| Situation | Engages? |
|---|---|
| Ignition off | Yes, immediately |
| Engine running, GPS shows ≤ 5 km/h for 30 s in a row | Yes |
| Engine running, moving (or crawling in traffic) | No, waits |
| Engine running, no GPS fix or a stale one (speed unknown) | No, waits for ignition off |
| Tracker reboots while driving with "engaged" saved in flash | Comes back as *pending* and re-checks before engaging |

The relay is wired to block the starter or fuel pump when energized, so a
dead tracker never strands the driver. Immobilizer commands need the PIN as
well as a whitelisted number, because SMS sender IDs can be spoofed. Repeated
wrong PINs lock the command for a set time.

## Alerts

| Alert | When |
|---|---|
| Geofence exit / return | Leaves or comes back into the zone (30 m buffer against GPS jitter) |
| Overspeed | Above the limit for 10 s; once per episode |
| Ignition on (guard mode) | Someone starts the vehicle while it's guarded |
| Towing (guard mode) | Moving with the ignition off |
| Power cut | Tracker's 12 V supply disconnected (tamper) |
| Backup battery low | Running on backup and nearly empty |
| Immobilizer engaged | Relay switched on, with location |
| Periodic report | Location every N seconds (`TRACK`) |

GPS positions are only trusted when the fix is valid, under 10 s old and
accurate (HDOP ≤ 5). When GPS is lost, `LOC` replies with the last known
position and how old it is.

## SMS commands

| Command | Effect |
|---|---|
| `LOC` | Google Maps link, speed, local time |
| `STATUS` | Ignition, power, GPS, immobilizer, guard, fence, tracking |
| `TRACK <s>` / `TRACK OFF` | Periodic location reports (min 60 s) |
| `FENCE <m>` / `FENCE OFF` | Geofence around the current position |
| `GUARD ON` / `GUARD OFF` | Parked mode: alert on ignition or towing |
| `SPEED <km/h>` / `SPEED OFF` | Overspeed alert |
| `IMMOB <pin>` | Immobilize (engages only when safe) |
| `RESUME <pin>` | Release the immobilizer |
| `HELP` | List commands |

## Layout

```
components/
  tracker_logic/   NMEA parser, geofence, immobilizer, alerts, SMS commands (pure C)
  gsm_modem/       AT-command driver for SIM800-class modems
    src/           Pure C - runs in PC tests
    port/esp32/    The only ESP32-specific part (UART + reset pin)
  sms_cmd/         SMS command parser: whitelist, PIN, lockout
host_tests/        Unity tests that run on a PC, with a scripted fake modem
scripts/           run_host_tests.ps1
docs/              ESP-IDF setup
```

## Design choices

- **Hardware behind interfaces.** The logic takes GPS, ignition and power
  readings in and gives relay commands and alerts out. Everything except the
  thin ESP32 layer runs in PC tests.
- **Corrupted GPS data is rejected.** Every NMEA sentence must pass its
  checksum, and impossible coordinates are discarded.
- **Simulated time.** Tests replay drives, reboots and GPS dropouts instantly.
- **The modem never loses a message.** "New SMS" notices that arrive during
  another command are queued. A modem that stops responding is reset and
  reconfigured.

## Running the tests (no hardware needed)

Requires CMake, Ninja and GCC.

```powershell
./scripts/run_host_tests.ps1
```

```
test_sms_cmd       18 tests  OK
test_at_parser      8 tests  OK
test_gsm_modem     22 tests  OK
test_nmea          11 tests  OK
test_geo            5 tests  OK
test_immobilizer   11 tests  OK
test_tracker       18 tests  OK
test_trk_commands  11 tests  OK
```

## Building for the ESP32

See [docs/setup-esp-idf.md](docs/setup-esp-idf.md). Requires ESP-IDF v5.3+.
