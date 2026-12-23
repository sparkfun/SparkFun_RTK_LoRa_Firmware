# RTK LoRa firmware v4

v4 replaces the v3.0.x firmware (`RTCM_TRX_FSS_RTK`, STM32CubeIDE) with one Arduino code base for four boards:
SparkFun RTK Torch, SparkPNT Facet FP, ST NUCLEO-WL55JC1 and SparkFun LoRaSerial. It uses the Universal FHSS
long-frame profile (GFSK 125 kb/s, 50 channels, 100 ms slots, AES-128-GCM) proven in Phase 0, and is
designed to meet 47 CFR § 15.247(a)(1)(i). v4.0 does not talk to v3.0.x radios.

The protocol is specified in `Phase0/Protocol_Spec_v4_DRAFT.md`; the plan is in `AGENTS/RTK_LoRa_Firmware_Proposal.md`.

## Layout

| Path | What |
| --- | --- |
| `libraries/RTK_LoRa_Core/` | Phase 1: the portable protocol core, an Arduino library with no Arduino or radio dependencies |
| `tests/host/` | Host unit tests for the core (CMake + CTest, any PC) |
| `tests/compile/CoreCompile/` | Compile-and-link check of the core for the STM32WLE5 and SAMD21 targets |
| `ci/v4-core.yml` | GitHub Actions workflow: host tests and both compile checks. Copy it to `.github/workflows/` to enable it |
| `RTK_LoRa/` | Phases 2 and 3: the board sketch (radio driver, ports, storage, link engine), `build.sh` and the images; see its README |
| `tests/sim/` | Host simulation of the board link engine: a Base and a Rover over a simulated air interface, with Phase 0 crypto timings |
| `tools/v4_link.py` | Bench link test for any two of Torch, Facet FP, NUCLEO and LoRaSerial (cabled) |
| `tools/v4_save.py` | Settings test: `AT+MODE=0` + `AT+SAVE` survive a restart and a saved Base starts by itself (LoRaSerial, NUCLEO) |
| `tools/v4_hand.py` | Guided LoRaSerial hands-on checks: LEDs, button, header port, RTCM end to end |
| `tools/ls_flash.py`, `tools/ls_base.py` | Flash a LoRaSerial; set a LoRaSerial or NUCLEO to a saved Base at the minimum drive (`--us-image` for full-power US images) |
| `tools/ls_rover_check.py` | Rover check with real RTCM: settings, counters, RTCM delivery per message type, listen start, re-lock time |
| `tools/sa_scan.py` | Siglent SSA3000X Plus: hop waterfall (all 50 channels) and zero-span D0/D1/P burst capture |
| `../Dockerfile`, `../.github/workflows/non-release-build.yml` | GitHub build of the US images (`RTK_LoRa/build.sh ci-us`): three zips, LoRaSerial, NUCLEO, Torch/Facet FP |

## Status

| Phase | State |
| --- | --- |
| 0. Spike | Done, 14–18 Dec 2026 (report: the "RTK LoRa Phase 0 report" doc) |
| 1. Core | Done 18 Dec 2026: core library and host tests |
| 2. STM32WL port | Done 18 Dec 2026: images built; bench gate PASS with and without encryption (Facet FPX-T e-Paper Base → Facet FPM-T OLED Rover, 60 dB) |
| 3. LoRaSerial port | Code 18 Dec 2026; bench tests PASS 22 Dec (links both ways with STM32WL, settings, LEDs, button, header, RTCM end to end) |
| Field trial (UK, low power) | 22–23 Dec 2026: Septentrio X5 Base → LoRaSerial → LoRaSerial → X5 Rover over the air, RTK Fixed. Found and fixed: LoRaSerial Base left its transmitter on after P (0.3.2); D0 lost near sensitivity because the E19 PA was enabled only at D0's launch (0.3.5); acquisition stuck on one weak channel (0.3.6: strongest recent channel first, then rotation) |
| GitHub build | 23 Dec 2026: US images (factory full drive, LoRaSerial header 57600, one Torch/Facet FP image), byte-identical GitHub / Docker / local builds; tested on both LoRaSerials (RTK Fixed). 0.3.9: NMEA sentences carried with RTCM3, for RTK Everywhere's LoRa radio test (PASS, FPM-T to FPX-T). 0.4.0: `AT+DIAG` status sentences on the data port. 0.4.1: factory `AT+FRQ` 910.000 (network E374), the same as RTK Everywhere's default LoRa Coordination Frequency |

## AT commands (firmware phase3-0.4.1)

All boards run the same command set. A command is a line ending in CR, LF or CR LF; the reply echoes the
command, then `OK` or `ERROR`. Most settings take `=value` to set and `?` to query. Changes stay in RAM until
saved (`AT+SAVE`, or `AT+SAVE=1` followed by `AT+TRANS`), and a save writes flash only if something changed.

**Command mode and data mode.** At power-up the radio is in command mode. `AT+TRANS` starts the link and
switches the port to data mode; with `AT+AUTO` > 0 that also happens by itself. To get back to command mode,
send `+++`. A Base needs at least 1 s of silence before `+++`, then either 1 s of silence or an `AT` command
(so `+++` inside RTCM stays data). A Rover escapes on `+++` straight away, as v3 did.

### Link and radio settings (saved)

| Command | Description | Factory default |
| --- | --- | --- |
| `AT+MODE=<0/1>` / `?` | Role: 0 = Base (transmits), 1 = Rover (receive only). | 1 (Rover) |
| `AT+PWR=<dBm>` / `?` | Transmit drive into the PA. Out-of-range values are clamped to the image's limits, which ATI shows: Torch / Facet FP and NUCLEO −17 to +14; LoRaSerial 2 to 20; UK_CABLED images are capped at the minimum. | Image minimum; US CI images: 14 (Torch / Facet FP, NUCLEO), 20 (LoRaSerial) |
| `AT+FRQ=<MHz> [<MHz>]` / `?` | Kept from v3 for compatibility. The radio hops on its own 50 channels; the first frequency only seeds the network ID, (kHz mod 65521) + 1 (915.000 → F6FC, 910.000 → E374). Both ends must use the same value. RTK Everywhere sends its LoRa Coordination Frequency here (default 910.000). | 910.000 910.000 (network E374, matching RTK Everywhere's default; 915.000 before 0.4.1) |
| `AT+NET=<hex>` / `?` | Network ID set directly, overriding the one derived from `AT+FRQ`; `AT+NET=0` goes back to `AT+FRQ`. The network ID selects the hop sequence and the default key. | 0 (from `AT+FRQ`) |
| `AT+KEY=<32 hex>` / `?` | Private AES-128 traffic key. `AT+KEY=0` or `AT+KEY=DEFAULT` goes back to the public default key for the network. The key is never echoed: the query only says `SET` or `DEFAULT`. | Public default key |
| `AT+DPRT=<0/1>` / `?` | Torch / Facet FP: which STM32 UART carries the data. 1 = UART2, shared with the command port; 0 = UART1, the GNSS port (commands stay on UART2). RTK Everywhere sets this itself (Facet FP: 0 normally, 1 for the LoRa RX test; Torch: the opposite). | 1 |
| `AT+PAYLOAD=<0/1>` / `?` | 0 = complete messages only: CRC-valid RTCM3 frames and checksum-valid NMEA sentences (with CR LF); the Rover never outputs a damaged message. 1 = transparent bytes; bytes in a lost cell are lost. | 0 |
| `AT+AUTO=<s>` / `?` | 1–60: start the link with the saved settings if no AT command arrives within that many seconds of power-up, and return to data mode after 60 s idle in command mode. 0 = wait for `AT+TRANS`. | LoRaSerial, NUCLEO: 2; Torch / Facet FP: 0 |
| `AT+SERIALSPEED=<baud>` / `?` | LoRaSerial only: baud rate of the TTL header (Serial1); USB ignores it. The reply goes out at the old rate, then the header switches. | 57600 (US CI image), 115200 (bench images) |
| `AT+DIAG=<s>` / `?` | A `$PRTKD` status sentence on the data port every `<s>` seconds in data mode (0 = off, up to 60), for hosts that only show the data port, such as RTK Everywhere's LoRa RX test. Fields are described in `RTK_LoRa/README.md`. | 0 (off) |

### Actions and information

| Command | Description |
| --- | --- |
| `AT` | Check: replies `OK`. |
| `ATI` | Board, firmware tag, clock and radio status, power limits, network, key (set or default), settings source, bench flags, and an AES-GCM self-test with seal and open times. |
| `AT+V?` | Version in v3 form: `version:4.0.0`. |
| `AT+ATTR?` | v3-style attribute list (version, mode, frequencies, power, dprt, net, key, auto, payload), as RTK Everywhere reads it. |
| `AT+STAT?` | Live counters. Base: slots, packets sent, late launches, channel use, packer counts. Rover: lock state, packets per position, auth failures, cells, parity recoveries, locks and losses, RSSI, acquisition times, listen start, output frames and drops. |
| `AT+TRANS` | Start the link with the RAM settings and enter data mode. A Base stays silent for 20 s first. |
| `AT+SAVE` | Save the RAM settings now. |
| `AT+SAVE=<0/1>` / `?` | v3 form: 1 = save once at the next `AT+TRANS`. |
| `AT+DEFAULT` | Factory settings in RAM (not saved until `AT+SAVE`). |
| `ATZ` | Restart the radio. |
| `AT+BAND`, `AT+TYPE`, `AT+BPS` | v3 commands with no meaning in v4: accepted, and fixed values are returned, so older hosts don't fail. |

### Bench test controls (RAM only, never saved)

| Command | Description |
| --- | --- |
| `AT+TEST=<0/1>` / `?` | Bench test mode: the Base sends a known test pattern instead of host data, the Rover compares what it receives (bit errors, per-slot events), and both print a status line every 5 s. |
| `AT+CRYPTO=<0/1>` / `?` | Test mode only: `0` sends frames in clear, so bit errors can be counted (GCM would hide them). |
| `AT+NOWAIT=<0/1>` / `?` | Test mode only: `1` shortens the Base's start-up silence from 20 s to 1 s. |
| `AT+RXSTART=<µs>` / `?` | Rover: retune at each hop, but start receiving this many µs into the slot (0 = straight after the hop; D0 starts at 10000). |

`AT+PAIR` is reserved for v4.1 and returns `ERROR`.

## The core

All in namespace `rtklora`; include `RtkLoraCore.h`.

| Module | Role | Spec |
| --- | --- | --- |
| `Hop` | 50-channel plan, per-network permutation, cold-start acquisition channel 36 (920.25 MHz) | 3.1, 3.2, 6 |
| `Timing` | Slot timing constants | 3.3 |
| `TxBudget` | Hard per-slot transmit gate (70 ms RF per visit) | 3.4 |
| `BaseScheduler` | When a Base retunes and launches; late packets skipped, never shifted; 20 s start-up silence | 3.3 |
| `RoverTracker` | Acquisition plan (strongest recent channel, then 36, 12, 24, 4, 44, 30, 5.1 s each) with a schedule sanity check, provisional lock, tracking, 600 ms lock loss | 6 |
| `LongFrame`, `Aead` | 255-byte frame, AES-128-GCM seal/open, parity recovery (rweather GCM vendored) | 4 |
| `Keys` | Network ID from `AT+FRQ`, public default key | 5 |
| `CellPacker` | Base: RTCM3 frames and NMEA sentences (or transparent bytes) into cells; 1 s age limit | 7 |
| `StreamAssembler` | Rover: cells back to complete, CRC-valid RTCM3 frames and checksum-valid NMEA sentences (or bytes) | 7 |
| `Rtcm3`, `Crc` | Message scanner: RTCM3 (CRC-24Q) and NMEA 0183 (checksum, CR LF); CRC-32 | 7, 10 |
| `AtCommands` | Command set with v3-compatible replies; `AT+SAVE` legacy forms | 8.3 |
| `Escape`, `HostSession` | Command/data mode, guard-time `+++`, `AT+AUTO` window, 60 s idle return | 8.2, 8.4 |
| `Settings` | Settings record (CRC-32), board profiles, save-if-changed, Base epoch store | 5, 10 |
| `DwellLedger` | Measures per-channel occupancy in a rolling window (tests and diagnostics) | 3.4 |
| `Platform` | Interfaces a board implements (clock, radio); Phase 0 radio lessons | — |

## Building and running the host tests

Needs CMake ≥ 3.16 and a C++11 compiler (GCC or Clang). From the repository root:

    cmake -S v4/tests/host -B build-host
    cmake --build build-host
    ctest --test-dir build-host --output-on-failure

The link-engine simulation builds the same way from `v4/tests/sim` (it compiles `RTK_LoRa/LinkEngine.cpp` twice,
once for the STM32WL timing and once for the SAMD21 path that seals a slot ahead).

The tests build with AddressSanitizer and UBSan by default (`-DRTK_SANITIZE=OFF` to turn off). What they prove:

| Test | Proves |
| --- | --- |
| `test_dwell` | Worst occupancy per channel ≤ 203.5 ms (+1 ms jitter) in any 20 s and ≤ 101.8 ms in any 10 s, against the 400 ms limit; equal channel use; stalls skip packets but never shift them; Base restarts keep the bound |
| `test_hop` | Spec test vector (network 0x1234), every network a permutation, channel plan inside 902–928 MHz |
| `test_frame` | AES-128-GCM against the NIST test vectors; frame seal/open; any bit flip rejected; parity rebuilds any one lost cell; pinned public default key |
| `test_rtcm` | CRC-24Q and CRC-32 check values; RTCM3 framing through noise and corruption; NMEA sentences (checksum, CR LF, false starts, length limit); end-to-end Base → Rover with 0 % and 5 % cell loss, RTCM3 and NMEA mixed (only intact messages delivered); 1 s age limit; transparent mode |
| `test_at` | RTK Everywhere's exact command sequence and v3 reply formats; legacy `AT+SAVE=1`; new commands; key never echoed; line assembly |
| `test_session` | `AT+AUTO` window keeps GNSS bytes; idle return; guard-time escape, including RTK Everywhere's `+++\r\n` + `AT+V?`; `+++` inside data stays data; Rover and Facet FP escapes |
| `test_settings` | Settings record, save-if-changed, power clamp, epochs never repeat across resets |
| `test_rover` | Lock within one hop cycle; tracking at ±50 ppm; packet loss; lock loss 600 ms after the Base stops; 10,000 corrupted headers give no lock; acquisition plan rotation; lock with channel 36 dead; re-acquisition on the strongest recent channel |

## Building the firmware

`v4/RTK_LoRa/build.sh` builds the bench images (UK_CABLED and US_ONLY) into `RTK_LoRa/images`; `build.sh ci-us`
builds the US images and packages them into `RTK_LoRa/ci_out` for the three GitHub artifacts. The GitHub workflow
(`.github/workflows/non-release-build.yml`, run by hand) and `compile_with_Docker.bat` run `ci-us` inside the
repository's `Dockerfile`, with pinned versions: arduino-cli 1.6.0, STMicroelectronics:stm32 3.1.0,
arduino:samd 1.8.13, the SparkFun SAMD boards from github.com/sparkfun/Arduino_Boards at b2ccf64, and RadioLib
8.0.0 at commit b79d343. No secrets are needed.

## Compile check on the targets

With arduino-cli and the STM32 (3.1.0) and SparkFun SAMD cores installed (see `Phase0/README.md`):

    arduino-cli compile --fqbn STMicroelectronics:stm32:GenWL:pnum=GENERIC_WLE5CCUX --library v4/libraries/RTK_LoRa_Core v4/tests/compile/CoreCompile
    arduino-cli compile --fqbn SparkFun:samd:LoRaSerial --library v4/libraries/RTK_LoRa_Core v4/tests/compile/CoreCompile

18 Dec 2026: STM32WLE5 31.9 KB flash, 12.1 KB RAM; SAMD21 27.7 KB flash, 13.9 KB RAM (core plus a minimal sketch).

## Licences

The core is MIT, like the rest of this repository. It includes code derived from Universal FHSS (MIT,
`libraries/RTK_LoRa_Core/LICENSE_UniversalFhss.txt`) and an unmodified subset of the rweather Arduino
Cryptography Library (MIT, `src/third_party/rweather/`).
