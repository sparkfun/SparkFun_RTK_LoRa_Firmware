# RTK_LoRa: the v4 board firmware (Phases 2 and 3)

One Arduino sketch for SparkFun RTK Torch, SparkPNT Facet FP and ST NUCLEO-WL55JC1 (STM32WLE5, Phase 2) and the
SparkFun LoRaSerial (SAMD21 + SX1276 in the E19-915M30S, Phase 3), built on the `RTK_LoRa_Core` library.

Every board leaves the factory as a Rover (`AT+MODE=1`), which never transmits. To make a Base, send
`AT+MODE=0` then `AT+SAVE`; the saved role applies from the next power-up (LoRaSerial and NUCLEO start by
themselves after 2 s, `AT+AUTO=2`). Firmware tag: phase3-0.4.1 (23 Dec 2026).

Factory `AT+FRQ` is 910.000 (network ID E374), the default LoRa Coordination Frequency in RTK Everywhere, so a
Torch or Facet FP updated to v4 and a LoRaSerial at factory settings find each other without any changes. Up to
0.4.0 it was 915.000 (F6FC). A unit with saved settings keeps its saved `AT+FRQ` after an update: send
`AT+FRQ=910.000` and `AT+SAVE`, or `AT+DEFAULT` and `AT+SAVE`, to move it over.

## Images

### Bench images (`images/`, built by `./build.sh`)

| Image | Board | AT+PWR range | Use |
| --- | --- | --- | --- |
| `RTK_LoRa_v4_TorchFacetFP_UK_CABLED` | Torch and Facet FP (one image) | −17 only | UK bench: always into attenuators |
| `RTK_LoRa_v4_TorchFacetFP_US_ONLY` | Torch and Facet FP (one image) | −17 to 14 | SparkFun Colorado only; cap set after US1 |
| `RTK_LoRa_v4_NUCLEO_WL55JC1_TCXO` | NUCLEO, standard | −17 to 14 | Bench; UK radiated only at −17 with ≤ 7 dBi |
| `RTK_LoRa_v4_NUCLEO_WL55JC1_XTAL` | NUCLEO, crystal-modified (trim 0x12) | −17 to 14 | As above |
| `RTK_LoRa_v4_LoRaSerial_UK_CABLED` | LoRaSerial | 2 only (about +14.5 dBm out) | UK bench: 10 W 30 dB pad first, at least 60 dB in all |
| `RTK_LoRa_v4_LoRaSerial_US_ONLY` | LoRaSerial | 2 to 20 (about +14.5 to +28 dBm) | SparkFun Colorado only |

Bench images start at the minimum drive and the LoRaSerial header at 115200. An out-of-range `AT+PWR` is
clamped (RTK Everywhere sends its own gain).

### US images (GitHub, `./build.sh ci-us`)

Built by `.github/workflows/non-release-build.yml` with the repository's `Dockerfile` (arduino-cli, cores and
RadioLib pinned; `compile_with_Docker.bat` does the same locally). Three artifacts, one zip each:

| Artifact | Images | Factory defaults |
| --- | --- | --- |
| `RTK_LoRa_v4_LoRaSerial_US_<tag>` | `LoRaSerial_US` | AT+PWR=20 (about +28 dBm), header 57600 baud |
| `RTK_LoRa_v4_NUCLEO_WL55JC1_US_<tag>` | `NUCLEO_WL55JC1_TCXO_US`, `NUCLEO_WL55JC1_XTAL_US` | AT+PWR=14 (+14 dBm) |
| `RTK_LoRa_v4_Torch_FacetFP_US_<tag>` | `TorchFacetFP_US` | AT+PWR=14 into the PA (conducted level to be measured, US1), AT+DPRT=1 |

**Full drive by default, for the USA.** Every unit still starts as a Rover, which never transmits. In the UK set
the minimum drive before making a Base: `v4/tools/ls_base.py --us-image` (LoRaSerial; add `--board nucleo-tcxo`
or `nucleo-xtal` for a NUCLEO). A factory reset returns a US image to full drive, as a Rover. GitHub, local
Docker and workspace builds of 0.3.7 were byte-identical.

Torch and Facet FP share one image: the radio hardware is identical, and RTK Everywhere (`LoRa.ino`,
`loraSetupCommon`) sends `AT+DPRT` before `AT+TRANS` for LoRa firmware 3.0.0 and later: 0 on a Facet FP (data on
UART1, the GNSS), 1 on a Torch. The factory value is 1, which direct-connect and pass-through bench use needs.

Flash Torch and Facet FP exactly as in Phase 0: RTK Everywhere serial menu s → h → 17, then
`STM32_Programmer_CLI` over the direct-connect port at 57600 (or `v4/tools/v4_link.py --flash`).
The `.bin` still goes at 0x08000000, so RTK Everywhere's own update path works unchanged.

Flash a LoRaSerial with the SparkFun BOSSA GUI (the `.bin`, SAMD21), with `v4/tools/ls_flash.py` (add
`--us-only` and `--image` for a US image), or with `v4/tools/v4_link.py --flash` (1200-baud touch, SAM-BA write
at 0x2000). Reprogramming erases its
saved settings (back to a Rover) and its epoch store (the next Base start picks a random epoch, so no nonce repeats).

## Ports

| Board | Commands | Data |
| --- | --- | --- |
| Torch | UART2 (PA2/PA3) | UART2 with `AT+DPRT=1` (factory, and RTK Everywhere's setting); UART1 (PA9/PA10) with `AT+DPRT=0` |
| Facet FP | UART2 | UART1 (the GNSS) with `AT+DPRT=0` (RTK Everywhere's setting); UART2 with `AT+DPRT=1` (factory) |
| NUCLEO | ST-LINK virtual COM port | same port |
| LoRaSerial | USB or Serial1 (the TTL header) | same: output to both, input from one at a time |

115200 8N1 (LoRaSerial header: see below). Nothing is printed unsolicited in normal use, because the command port can also be the data port.
PB2 (`LoRa_STATUS_OUT`, NUCLEO green LED) pulses for 50 ms on each packet sent or received.

LoRaSerial ports: the port that sent last owns the input until it has been silent for 500 ms; bytes from the other
port meanwhile are dropped, so an RTCM stream on Serial1 and a command typed on USB never mix. USB output only
goes out while a program has the port open. RTS is held low (ready) and CTS is ignored: no flow control.

Serial1 speed: `AT+SERIALSPEED=<baud>` (2400, 4800, 9600, 14400, 19200, 38400, 57600 or 115200; factory 115200
in the bench images, 57600 in the US images, as the original LoRaSerial firmware). `AT+SERIALSPEED?` reads it. The reply goes out at the old
speed, then Serial1 switches; `AT+SAVE` keeps it. USB ignores it. Other boards reply ERROR (their UART speeds
are fixed by RTK Everywhere). At 9600 baud and below, a busy RTCM stream (over about 900 bytes/s) can be more
than the port carries: the Rover drops what does not fit and counts it (`AT+STAT?`, Output `dropped=`).

## LoRaSerial LEDs and button

| LED | Meaning |
| --- | --- |
| Blue | Pulse on each packet sent (Base) or received (Rover) |
| Yellow | On in command mode; pulses on serial traffic in data mode |
| Green 1–4 | Rover locked: signal bars (level at the connector, reported RSSI − 8 dB): 4 at ≥ −70 dBm, 3 to −85, 2 to −95, 1 below. Rover searching or Base in its 20 s silence: a sweep. Base transmitting: green 1 on. Command mode: off. Radio disabled: all blink |

Button: hold it and the green LEDs count 1, 2, 3 bars at 0, 3 and 6 s. Let go before 10 s: nothing (3 s and 6 s
are kept for pairing in v4.1). Hold 10 s: all LEDs flash, factory settings (Rover, the image's factory drive,
`AT+AUTO=2`) are saved and the board restarts.

At power-up the board ID divider is read: a 433 or 868 MHz LoRaSerial keeps its radio off (ATI: `RADIO DISABLED`).
ATI also reports whether the 48 MHz clock is locked to the 32.768 kHz crystal, and where the settings are stored.

## Commands

The core command set is in `Phase0/Protocol_Spec_v4_DRAFT.md` § 8.3 (`AT+V?`, `AT+MODE`, `AT+PWR`, `AT+FRQ`,
`AT+DPRT`, `AT+ATTR?`, `AT+TRANS`, `AT+SAVE`, `AT+DEFAULT`, `AT+AUTO`, `AT+NET`, `AT+KEY`, `AT+PAYLOAD`,
`AT+STAT?`).

What the link carries (`AT+PAYLOAD`):
- `AT+PAYLOAD=0` (factory): complete messages only. The Base forwards complete, CRC-valid RTCM3 frames and
  complete, checksum-valid NMEA 0183 sentences (`$...*hh` or `!...*hh`, up to 256 characters, sent with their
  CR LF); everything else on its data port is dropped (`AT+STAT?` Packer `ignored=`). The Rover outputs only
  complete messages, so a lost cell never produces a corrupt frame or sentence. NMEA was added in 0.3.9 so that
  RTK Everywhere's LoRa TX / RX test, which sends `$GNTXT` sentences, works with v4 (v3 forwarded any bytes).
- `AT+PAYLOAD=1`: transparent bytes, in order; bytes in a lost cell are lost.

The board adds:

| Command | Meaning |
| --- | --- |
| `ATI` | Firmware, board, clock lock, radio init code, oscillator, crystal trim, settings, AES self-test and timing |
| `ATZ` | Reset (on a Torch in direct connect this returns to the STM32 bootloader) |
| `AT+TEST=0/1/?` | Bench test mode: the Base sends a PRBS-9 pattern, the Rover checks it and prints Phase 0-style status lines every 5 s. RAM only |
| `AT+CRYPTO=0/1/?` | Test mode only: clear-text frames so bit errors can be counted. RAM only |
| `AT+NOWAIT=0/1/?` | Test mode only: 1 s Base start-up silence instead of 20 s. RAM only |
| `AT+RXSTART=<µs>/?` | Rover bench control: tune at each hop but start receiving this many µs into the slot (0 = right after the hop, the default; D0 begins at 10000). RAM only |
| `AT+DIAG=<s>/?` | Status sentence on the data port every `<s>` s in data mode (0 = off, the default; up to 60). Saved with `AT+SAVE`, so it also shows where only the data port is visible (RTK Everywhere's LoRa RX test, menu 26). Rover: `$PRTKD,R,<ACQ/PRO/LCK>,clk=,up=,ch=,rx=,bad=,auth=,rej=,cand=,fs=,err=,locks=,loss=,cells=,out=,drop=,rssi=*hh`; Base: `$PRTKD,B,<WAIT/RUN>,clk=,up=,slots=,sent=,late=,frames=,ignored=*hh`. `clk` = MSI locked to the 32.768 kHz crystal, `rx`/`bad` = receptions passed/rejected by the radio, `rej` = authentic but off-schedule, `cand`/`fs` = lock candidates / false starts, `err` = timing error (µs) of the last lock confirmation (±2000 allowed). `ls_rover_check.py --diag N` sets and saves it |

`AT+STAT?` also reports, on a Base, `Launch late (us) D0/D1/P` (mean and maximum lateness against the schedule)
and, on a Rover, `Listen start` (how far into each slot the receiver runs on the new channel) and `Acquire`
(the last and longest lock time, the channel it locked on, false starts and the acquisition plan).

Rover acquisition (0.3.6): the Rover listens on one channel for 5.1 s (just over a hop cycle), starting with the
strongest channel heard in the last 2 minutes (after a fade or a restart), then 36, 12, 24, 4, 44, 30 in turn. A
cold start begins on 36 as before; lock time at good signal is 2.5 s on average, 5 s at most.

The RF bench commands of the Phase 0 spike (`AT+CW`, `AT+CWP`, `AT+SWEEP`, `AT+RSSI`) are not in v4: they
transmit without hopping. Use the Phase 0 spike images for RF measurements.

## Bench test (Phase 2 gate: Facet FPX-T e-Paper Base → Facet FPM-T OLED Rover through attenuators)

    python v4\tools\v4_link.py --base fpx-t --base-port COM39 --rover fpm-t --rover-port COM33 --pads 60 --flash

`fpx-t` and `fpm-t` both use the Torch / Facet FP image; the names only set the unit's measured output at minimum
drive (T2-UK: FPX-T +2.0 dBm, FPM-T −0.1 dBm) for the expected RSSI, and label the logs. `facet`, `torch`,
`nucleo-xtal` and `nucleo-tcxo` still work for other pairings.

This pair is also the widest frequency spread of the Phase 0 units: FPX-T about −10 ppm, FPM-T about −4 to
−5 ppm, so about 5–6 kHz apart at 915 MHz (2 % of the 312 kHz receive filter). It is a good check that the
link does not need frequency tracking.

The tool checks both boards run a v4 UK_CABLED image, starts the Rover and the Base in test mode at minimum
drive, runs 300 s and a Base restart, and scores the Phase 0 criteria. It refuses less than 40 dB of pads with a
Torch or Facet FP transmitting and stops the Base if the Rover's RSSI is above −25 dBm.

## Results

| Date | Test | Result | Notes |
| --- | --- | --- | --- |
| 18 Dec 2026 | Phase 2 gate, AT+CRYPTO=1: Facet FPX-T e-Paper Base (COM39) → Facet FPM-T OLED Rover (COM33), 60 dB pads, NET 1234, 300 s + restart (phase2-0.2.0, log V4LINK_20261218_152534) | PASS (25/25) | Lock 2.53 s; locks 1, losses 0; cells 6046/6046; D0/D1/P 100/100/100 % over 3023 slots; parityRec 0; authFail 0; bitErr 0/10.9 M; Base late/overrun/budgetRefused 0, seal max 3146 µs; channel use 183–186. Restart: loss reported in 0.17 s, re-lock 22.6 s (20 s Base silence), cells 712/712. RSSI −49.5 dBm against −59 expected: the Facet FP reads high (the same FPM-T read 6.4 dB high at −99.4 dBm in Phase 0 T4), most likely the front-end module's receive gain ahead of the radio; leakage cannot explain it (it would need under 52 dB of coupling from the Base). The two authFail counts after the run (RSSI −96.5 and −94 dBm) are packets cut short when the Base was stopped, as in T8c. FPX-T and FPM-T are about 5–6 kHz apart: no loss without frequency tracking |
| 18 Dec 2026 | Phase 2 gate, AT+CRYPTO=0 (clear frames, bit errors counted): same pair, set-up and image (log V4LINK_20261218_153658) | PASS (25/25) | Lock 2.53 s; locks 1, losses 0; cells 6048/6048; D0/D1/P 100/100/100 % over 3024 slots; parityRec 0; authFail 0; **bitErr 0/10.9 M**; Base late/overrun/budgetRefused 0 (seal max 59 µs with no AES); channel use 183–186; RSSI −49.5 dBm. Restart: loss 0.18 s, re-lock 22.6 s, cells 714/714. **Phase 2 gate passed** |
| 18 Dec 2026 | Roles swapped, AT+CRYPTO=1: Facet FPM-T OLED Base (COM33) → Facet FPX-T e-Paper Rover (COM39), 60 dB (log V4LINK_20261218_154423) | PASS (25/25) | Lock 2.53 s; locks 1, losses 0; cells 6046/6046; D0/D1/P 100 % over 3023 slots; parityRec 0; authFail 0; bitErr 0/10.9 M; Base clean, seal max 3140 µs; channel use 183–186. Restart: loss 0.18 s, re-lock 22.6 s, cells 712/712. RSSI −52.5 dBm against −61.1 dBm at the connector. **RSSI offset**: from the two runs (same pads both ways), the FPM-T reads +9.5 dB and the FPX-T +8.6 dB above the level at the connector (±1 dB: T2 levels exclude the u.FL lead, cable allowance 1 dB). This matches the SKY65313-21 receive path (LNA about 16 dB less the external filter and matching) ahead of the radio, whose RSSI the firmware reports. `v4_link.py` now adds a per-board Rover offset to the expected RSSI. Note for sensitivity: with that LNA (datasheet NF 1.9 dB cascaded) a Facet FP should out-hear the NUCLEO, yet Phase 0 T4 had it about 2.5 dB worse. Phase 0 T4 is provisional: repeat to `Phase0/T4-ISO_Sensitivity_Procedure.md` |
| 18 Dec 2026 | Phase 3, AT+CRYPTO=1: LoRaSerial Base (COM42) → LoRaSerial Rover (COM43), 60 dB (10 W 30 dB pad first), both flashed by `--flash` (phase3-0.3.0, log V4LINK_20261218_180445) | PASS (25/25) | Lock 2.57 s; locks 1, losses 0; cells 6004/6004; D0/D1/P 100 % over 3002 slots; parityRec 0; authFail 0; bitErr 0/10.9 M; Base late/overrun/budgetRefused 0, seal max 7568 µs (SAMD21, sealed a slot ahead); channel use 183–186. Restart: loss 0.26 s, re-lock 22.6 s, cells 754/754. RSSI −39.0 dBm against −38.5 expected (+14.5 dBm out, 61 dB, +8 dB E19 LNA). First run of the SAMD21 flash code: the Base's first start after the reflash wrote a random epoch to the NVM row (the link does not start if that write fails) |
| 22 Dec 2026 | Phase 3, AT+CRYPTO=1: LoRaSerial 1 Base (COM42) → Facet FPM-T OLED Rover (COM33), SX1276 → STM32WL. Chain: RP-SMA adapter, RG316 250 mm A, 30 dB 10 W, 20 dB A, 10 dB A, RG316 BNC-SMA 550 mm A, BNC-TNC adapter: 60.6 dB measured (tg_cal) + about 0.2 dB of adapters (log V4LINK_20261222_144147) | PASS (25/25) | Lock 2.58 s; locks 1, losses 0; cells 5982/5982; D0/D1/P 2990/2991/2991 over 2991 slots; parityRec 1, authFail 1 (one D0 packet at slot 1501, channel 12 = 908.25 MHz, recovered from parity: a single corrupted packet, possibly a phone in the 880–915 MHz uplink band); bitErr 0/10.8 M; Base late/overrun/budgetRefused 0, seal max 7570 µs; channel use 183–186. Restart: loss 0.31 s, re-lock 22.6 s, cells 730/730. RSSI −42.0 dBm against −36.8 expected: 5 dB more loss than the measured chain, on the Facet side (BNC-TNC adapter and the Facet's TNC connector path, not measured; the Phase 2 tests reached the radio differently). To check |
| 22 Dec 2026 | Phase 3, AT+CRYPTO=1: Facet FPX-T e-Paper Base (COM39) → LoRaSerial 2 Rover (COM43), STM32WL → SX1276. Same chain as the row above, ends swapped (60.8 dB) (log V4LINK_20261222_145610) | PASS (25/25) | Lock 2.54 s; locks 1, losses 0; cells 5992/5992; D0/D1/P 2996/2993/2995 over 2996 slots (4 imperfect slots, scattered: D1 on ch 3, 45, 43, P on ch 24; all cells recovered from parity, parityRec 3); authFail 0; bitErr 0/10.8 M; Base late/overrun/budgetRefused 0, seal max 3135 µs; channel use 183–186. Restart: loss 0.17 s, re-lock 22.6 s, cells 760/760. RSSI −49.0 dBm against −50.8 expected (+1.8 dB). The SX1276 Rover's occasional missed D1 / P packet (0.1 %) matches Phase 0 T8b (99.93–99.97 %). With this path reading as expected, the FPM-T's 5 dB shortfall in the row above is in the FPM-T (its TNC connector or internal lead), not in the chain or the adapter |
| 22 Dec 2026 | Phase 3 settings test (`v4_save.py`), LoRaSerial 1 (COM42), RF port into the 60.8 dB chain (log V4SAVE_20261222_151332) | PASS (12/12) | A: `AT+MODE=0`, `AT+NET=4321`, `AT+AUTO=0`, `AT+SERIALSPEED=57600` all kept through `AT+SAVE` + `ATZ`; "Settings: loaded from flash". B: saved as a Base with `AT+AUTO=2`, restarted and left alone: started as a Base by itself and transmitted (slots 108, sent 323, late 0, seal max 7322 µs). C: `AT+DEFAULT` + `AT+SAVE` + restart: Rover, AUTO 2, 115200, loaded from flash; the board is left at factory settings. The SAMD21 flash rows work for settings as well as the epoch. Board ID read 1.64–1.69 V across restarts (inside the ±5 % window round 1.64 V, but near its top) |
| 22 Dec 2026 | Phase 3 test 4, LEDs (`v4_hand.py leds`): LoRaSerial 1 Base → LoRaSerial 2 Rover through the 60.8 dB chain (log V4HAND_20261222_152938) | PASS (7/7) | Seen: yellow on in command mode; green sweep on a searching Rover and during the Base's 20 s silence; Base transmitting: green 1 + blue pulses; Rover locked: 4 bars + blue pulses (about −47 dBm at its connector); Rover back to the sweep when the Base stopped |
| 22 Dec 2026 | Phase 3 test 4, button (`v4_hand.py button`), LoRaSerial 1 (log V4HAND_20261222_153751) | PASS (5/5) | Test network 2345 saved first. Held about 7 s: green counted 1, 2, 3; on release nothing happened (network still 2345). Held over 10 s: all LEDs flashed three times, the board restarted at factory settings, saved (network F6FC from the default frequency, Rover, AUTO 2, "loaded from flash") |
| 22 Dec 2026 | Phase 3 test 4, header (`v4_hand.py header`), LoRaSerial 1 with a 3.3 V USB-serial adapter (COM6) on the header (log V4HAND_20261222_154503) | PASS (7/7) | Commands over the header at 115200 (`AT`, `ATI`), every reply also on USB (output to both ports). `AT+SERIALSPEED=57600`: OK at 115200, then answers at 57600; back to 115200 the same way. One port at a time: `AT+V?` on USB right after header input was dropped; the same command after 0.8 s of header silence was answered |
| 22 Dec 2026 | Phase 3 test 4, RTCM end to end (`v4_hand.py rtcm`), twice: RTCM3 frames into LoRaSerial 1's header (Base) at about 1.2 kB/s for 120 s, out of LoRaSerial 2's USB (Rover) (logs V4HAND_20261222_154604, _154937) | PASS (5/5, both runs) | 480/480 frames each run, none damaged, out of order or duplicated, no stray bytes; delay median 0.28 s, max 0.44 s; Base Packer frames 480, aged 0, overflow 0. **Bug found**: the Rover's `Output: dropped=49701` (37 % of the bytes) was its header output: phase3-0.3.0 was built against a cached core compiled without the buffer flags, so the core's UART code used 256-byte buffers on the SAMD21 and 64-byte buffers on the STM32WL (where the Facet sends RTCM to its GNSS receiver). Fixed in phase3-0.3.1: `build.sh` compiles with `--clean` and checks `Uart::availableForWrite` in every image for a 1024-byte buffer; `v4_hand.py rtcm` now fails if the Rover drops header output. Re-test with 0.3.1 |
| 22 Dec 2026 | phase3-0.3.1, AT+CRYPTO=1: LoRaSerial 1 Base → LoRaSerial 2 Rover, 60.8 dB chain, both flashed by `--flash` (log V4LINK_20261222_161243) | PASS (25/25) | Lock 2.56 s; locks 1, losses 0; cells 6004/6004; D0/D1/P 100 % over 3002 slots; parityRec 0; authFail 0; bitErr 0/10.9 M; Base clean, seal max 7577 µs; channel use 183–186. Restart: loss 0.21 s, re-lock 22.6 s, cells 758/758. RSSI −38.5 dBm against −38.3 expected |
| 22 Dec 2026 | phase3-0.3.1, test 4 RTCM end to end again (`v4_hand.py rtcm`) (log V4HAND_20261222_162118) | PASS (6/6) | 480/480 frames, none damaged, out of order or duplicated, no stray bytes; delay median 0.30 s, max 0.44 s; **Rover header output dropped 0 bytes** (0.3.0: 37 %). Base Packer frames 480, aged 0, overflow 0. The Rover's `gaps=12` are the cells it missed after the Base was stopped at the end (cells 2544/2554), before it declared the loss |
| 22 Dec 2026 | Real RTCM over the air: Septentrio X5 Base → LoRaSerial 1 (Base, AT+PWR=2, stubby antenna behind a 41 dB, then 31 dB pad) ~~~ LoRaSerial 2 (Rover, stubby antenna) → X5 Rover (`ls_rover_check.py`) | PASS | X5 Rover RTK Fixed. Both X5 ports at 115200 (the v4 header default; 57600 at first gave no RTCM). 31 dB: 99 % of the once-a-second messages, 648/650 cells, about −101 dBm at the connector. 41 dB (−107 dBm): about 70 %. **Finding**: the Rover received no D0 at all near sensitivity (pkts 0/324/325), every D0 cell rebuilt from parity |
| 22 Dec 2026 | Analyser (`sa_scan.py`): waterfall, 120 s, 50 MHz span; burst capture of channel 25 (10 visits) | Waterfall PASS; **bug found** | All 50 channels within 5 s, evenly used (23–39 sweeps each); level falls 7.5 dB from 902 to 926 MHz (Base + stubby antennas). Burst: D0, D1 and P at the same level (−67.7 dBm) but the **LoRaSerial Base stayed in transmit after P until the next hop** (RF on about 49–99.5 ms, about 85 ms per slot): the SX1276 keeps transmitting after PacketSent until its mode changes. Fixed in 0.3.2 (standby after the last packet) |
| 23 Dec 2026 | D0 investigation, over the air at 34 dB (≈ −107 dBm at the Rover's connector): 0.3.2/0.3.3 Rover diagnostics (`Listen start`, `AT+RXSTART`) | Cause found | Old Base (0.3.1), 63 min: D0 0, D1/P 81 %, cells 79 %, 23 lock losses. Rover listen start 1.7–6.0 ms (receiver ready well before D0 at 10 ms); with AT+RXSTART=8500 (receiver started 0.5 ms before D0) still D0 0/567: not the Rover. **Cause**: the Base's standby at each hop drops the E19's PA enable (TXEN); it came back only at D0's launch, so D0's preamble and sync word went out while the PA was still coming up. D1 and P had TXEN on from the previous packet. 0.3.5: TXEN set when D0 is staged (8 ms ahead; no RF, the SX1276 PA is off in FSTX). (0.3.4 fixed a 640-byte reply buffer that cut ATI's OK in 0.3.3.) |
| 23 Dec 2026 | phase3-0.3.5 Base → 0.3.4 Rover, over the air, 34 dB then 37 dB pad (`ls_rover_check.py`) | PASS | 34 dB, 4880 slots: **D0/D1/P 4850/4851/4845**, parityRec 5. 37 dB (≈ −104 dBm at the connector), 634 slots: D0/D1/P 613/616/614, cells 1238/1268, 100 % of messages, re-lock 1 s. At 40 dB the Rover, once it lost lock, could not re-acquire (acquisition listens only on channel 36, 920.25 MHz) |
| 23 Dec 2026 | Analyser burst capture, channel 25, 0.3.5 Base (37 dB pad, 200 ms sweeps, log sa_burst_ch25_20261223_092039) | PASS | Every packet 17.3 ms, P included: the transmitter now switches off after P (0.3.1: P burst 50.7 ms). D0 → D1 20.0 ms, D1 → P 20.0 ms (0.3.1: D0 → D1 19.3 ms, D0's first ~0.7 ms below the threshold while the PA came up). D0, D1, P all −70.5 dBm |
| 23 Dec 2026 | GitHub / Docker US build phase3-0.3.8 (`build.sh ci-us`): LoRaSerial 2 flashed with BOSSA from the local Docker `ci_out` (byte-identical to the GitHub artifacts and to the workspace build), as Rover; 0.3.5 Base; X5 Rover port at 57600 | PASS | US factory defaults confirmed in ATI: AT+PWR=20 (max 20), header 57600, Rover. 2077 slots with every packet (D0/D1/P 2077 each), then after a restart 330/330/329, 100 % of RTCM messages, 0 bytes dropped at 57600. Cold-start lock 0.9 s on ch 36; re-lock with history 4.2 s on ch 25. **X5 Rover RTK Fixed** |
| 23 Dec 2026 | Both LoRaSerials on the 0.3.8 US image: LoRaSerial 1 Base (`ls_base.py --us-image`: AT+PWR=2 set and read back before Base mode, saved; 34 dB pad on its stubby antenna), LoRaSerial 2 Rover; both X5 ports at 57600 (the US image's header default) | PASS | Real RTCM over the air, X5 Rover RTK Fixed. The full US configuration apart from the Base's drive (held at the minimum for the UK) |
| 23 Dec 2026 | phase3-0.3.9 US image (NMEA carried with RTCM3) on both Facets, under RTK Everywhere: FPM-T menu 27 (dedicated LoRa TX test; antenna behind a 43 dB pad) to FPX-T menu 26 (LoRa RX direct connect) | PASS | Every `$GNTXT` sentence the FPM-T sent after the FPX-T started arrived complete with valid checksum and CR LF: 97 in a row (counter 29 to 125), none missing, none corrupted. ATTR on both: mode 1, 915 MHz, net F6FC, dprt 1, payload 0. With 0.3.8 (RTCM3 only) the same test delivered nothing, because the text was dropped |
| 23 Dec 2026 | FPX-T (0.3.9 US) as Rover under `ls_rover_check.py --rtk-sequence` (RTK Everywhere's exact menu 26 set-up, STM32 started by the tool), LoRaSerial 1 Base (0.3.8 US, drive 2, 34 dB pad), real RTCM | PASS | Lock 3.6 s on ch 36, 212 RTCM frames in 30 s, 100 % of 1 Hz messages, 0 bad CRC, cells 660/668, authFail 13, RSSI −61. The same FPX-T in menu 26 itself (STM32 reset and set up by RTK Everywhere), same Base: silent, no beeps (open). Simulation (0.4.0): a Rover clock error of up to ±1 % and a Base swap (new epoch) both lock cleanly, so neither explains it; 0.4.0 adds `AT+DIAG` to see the Rover's state inside menu 26 |
| 23 Dec 2026 | FPX-T in RTK Everywhere's LoRa RX test (menu 26) with the Coordination Frequency matched to LoRaSerial 1's `AT+FRQ` (the earlier silence: RTK Everywhere sends 910.000 by default, network E374, while the Base was on 915.000, F6FC; every packet was rejected for the wrong network ID, seen with `AT+DIAG`). Listened with `rtcm_listen.py`, 300 s | PASS | 1957 CRC-valid RTCM3 frames, 722 bytes/s, 0 failed CRC, 0 other bytes; first frame 0.7 s after opening the port. 93–94 % of each 1 Hz message, about 97 % leaving out a 10 s gap at the end (288–297 s; cause not recorded) and two 1 s gaps (62, 71 s). 0.4.1 makes 910.000 the factory `AT+FRQ` |

## Bench tests (Phase 3: LoRaSerial)

UK rule: radiated power at most −10 dBm EIRP. A LoRaSerial transmitting at the minimum drive (about +14.5 dBm):
cabled, the 10 W 30 dB pad on its output first and at least 60 dB in all; on an antenna, at least 24.5 dB + the
antenna gain in dBi (30 dB for up to 5 dBi). A NUCLEO radiates only at −17 dBm with an antenna of up to 7 dBi.
Note (23 Dec): the LoRaSerial leaks around −25 dBm EIRP at the minimum drive with its antenna removed, so pads
alone cannot take a Rover near sensitivity on the bench; keep the minimum drive as well.

Over the air with real RTCM (Septentrio X5 pair): `ls_base.py` (Base at the minimum drive, saved),
`ls_rover_check.py` (Rover state, counters, RTCM delivery, re-lock time), `sa_scan.py` (analyser waterfall and
D0/D1/P burst capture).

    python v4\tools\ls_base.py --port COM42 --us-image --start
    python v4\tools\ls_rover_check.py --rover-port COM43 --seconds 30
    python v4\tools\sa_scan.py --sa 192.168.0.213 --burst 25 --captures 10 --burst-sweep 0.2

Cabled link and settings tests:

    python v4\tools\v4_link.py --base loraserial --base-port COMa --rover loraserial --rover-port COMb --pads 64 --flash
    python v4\tools\v4_link.py --base loraserial --base-port COMa --rover fpm-t --rover-port COM33 --pads 64
    python v4\tools\v4_link.py --base fpx-t --base-port COM39 --rover loraserial --rover-port COMb --pads 64
    python v4\tools\v4_save.py --board loraserial --port COMa --pads 64

`v4_save.py` checks that `AT+MODE=0` and `AT+SAVE` survive a restart, that a saved Base starts by itself after
power-up (it transmits for a few seconds at minimum drive), and leaves the board at factory settings.

## Not in v4.0 yet

- Rover frequency tracking: the STM32WL radio measures carrier error only in LoRa mode, not in GFSK.
  The worst pair measured (about 6 ppm apart) lost nothing in the Phase 2 tests.
- Pairing (`AT+PAIR`, the LoRaSerial button at 3 s / 6 s): v4.1.
- A watchdog: not enabled yet on any board.
