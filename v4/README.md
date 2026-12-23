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
| `RTK_LoRa/` | Phase 2: the board sketch (radio driver, ports, storage, link engine) and its images; see its README |
| `tests/sim/` | Host simulation of the board link engine: a Base and a Rover over a simulated air interface, with Phase 0 crypto timings |
| `tools/v4_link.py` | Bench link test for any two of Torch, Facet FP, NUCLEO and LoRaSerial (cabled) |
| `tools/v4_save.py` | Settings test: `AT+MODE=0` + `AT+SAVE` survive a restart and a saved Base starts by itself (LoRaSerial, NUCLEO) |

## Status

| Phase | State |
| --- | --- |
| 0. Spike | Done, 14–18 Dec 2026 (report: the "RTK LoRa Phase 0 report" doc) |
| 1. Core | Done 18 Dec 2026: core library and host tests |
| 2. STM32WL port | Done 18 Dec 2026: images built; bench gate PASS with and without encryption (Facet FPX-T e-Paper Base → Facet FPM-T OLED Rover, 60 dB) |
| 3. LoRaSerial port | Code and images 18 Dec 2026 (flash storage, LEDs, button, ports, random epoch start); bench tests to run |

## The core

All in namespace `rtklora`; include `RtkLoraCore.h`.

| Module | Role | Spec |
| --- | --- | --- |
| `Hop` | 50-channel plan, per-network permutation, acquisition channel 36 (920.25 MHz) | 3.1, 3.2, 6 |
| `Timing` | Slot timing constants | 3.3 |
| `TxBudget` | Hard per-slot transmit gate (70 ms RF per visit) | 3.4 |
| `BaseScheduler` | When a Base retunes and launches; late packets skipped, never shifted; 20 s start-up silence | 3.3 |
| `RoverTracker` | Acquisition with a schedule sanity check, provisional lock, tracking, 600 ms lock loss | 6 |
| `LongFrame`, `Aead` | 255-byte frame, AES-128-GCM seal/open, parity recovery (rweather GCM vendored) | 4 |
| `Keys` | Network ID from `AT+FRQ`, public default key | 5 |
| `CellPacker` | Base: RTCM3 frames (or transparent bytes) into cells; 1 s age limit | 7 |
| `StreamAssembler` | Rover: cells back to complete, CRC-valid RTCM3 frames (or bytes) | 7 |
| `Rtcm3`, `Crc` | RTCM3 scanner (CRC-24Q), CRC-32 | 7, 10 |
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
| `test_rtcm` | CRC-24Q and CRC-32 check values; RTCM3 framing through noise and corruption; end-to-end Base → Rover with 0 % and 5 % cell loss (only intact frames delivered); 1 s age limit; transparent mode |
| `test_at` | RTK Everywhere's exact command sequence and v3 reply formats; legacy `AT+SAVE=1`; new commands; key never echoed; line assembly |
| `test_session` | `AT+AUTO` window keeps GNSS bytes; idle return; guard-time escape, including RTK Everywhere's `+++\r\n` + `AT+V?`; `+++` inside data stays data; Rover and Facet FP escapes |
| `test_settings` | Settings record, save-if-changed, power clamp, epochs never repeat across resets |
| `test_rover` | Lock within one hop cycle; tracking at ±50 ppm; packet loss; lock loss 600 ms after the Base stops; 10,000 corrupted headers give no lock |

## Compile check on the targets

With arduino-cli and the STM32 (3.1.0) and SparkFun SAMD cores installed (see `Phase0/README.md`):

    arduino-cli compile --fqbn STMicroelectronics:stm32:GenWL:pnum=GENERIC_WLE5CCUX --library v4/libraries/RTK_LoRa_Core v4/tests/compile/CoreCompile
    arduino-cli compile --fqbn SparkFun:samd:LoRaSerial --library v4/libraries/RTK_LoRa_Core v4/tests/compile/CoreCompile

18 Dec 2026: STM32WLE5 31.9 KB flash, 12.1 KB RAM; SAMD21 27.7 KB flash, 13.9 KB RAM (core plus a minimal sketch).

## Licences

The core is MIT, like the rest of this repository. It includes code derived from Universal FHSS (MIT,
`libraries/RTK_LoRa_Core/LICENSE_UniversalFhss.txt`) and an unmodified subset of the rweather Arduino
Cryptography Library (MIT, `src/third_party/rweather/`).
