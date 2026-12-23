# Next tests (updated Wed 23 Dec 2026, afternoon)

## Facet FP radio test under RTK Everywhere (0.3.9): PASS 23 Dec

phase3-0.3.9 (RTCM3 mode also carries checksum-valid NMEA with CR LF) on both Facets. FPM-T menu 27 TX test
(antenna, 43 dB pad) to FPX-T menu 26 RX direct connect: 97 consecutive `$GNTXT` sentences, none lost or corrupted.

Then (same afternoon): FPX-T Rover with LoRaSerial 1 Base, real RTCM: PASS through `ls_rover_check --rtk-sequence`
(the tool starts the STM32), but silent in menu 26 itself. Next: 0.4.0 with `--diag 1` saved, then menu 26: the
`$PRTKD` lines show whether the Rover hears packets (rx/bad), authenticates them (auth), and why it does not lock
(rej / cand / fs / err / clk).

Cause found (same evening): RTK Everywhere sent its default LoRa Coordination Frequency 910.000 (network E374);
the Base was on 915.000 (F6FC). `$PRTKD` showed rx = auth (every packet rejected for the wrong network). With
the frequencies matched: menu 26 PASS, 1957 RTCM frames in 300 s (`rtcm_listen.py`). 0.4.1: factory AT+FRQ 910.000.

Still to do:
- For UK TX tests set RTK Everywhere's LoRa transmit gain to -17 (the menu 27 test sends AT+PWR with it).

## GitHub US build (0.3.8): LoRaSerial PASS 23 Dec

`.github/workflows/non-release-build.yml` + `Dockerfile` run `v4/RTK_LoRa/build.sh ci-us`: three artifacts
(LoRaSerial, NUCLEO TCXO + XTAL, Torch/Facet FP combined), factory AT+PWR at the board's maximum, LoRaSerial
header 57600. GitHub, local Docker and workspace builds are byte-identical. LoRaSerial 2 on the US image as a
Rover: 100 % of RTCM, X5 Rover RTK Fixed. Next: NUCLEO with the X5 pair (UK: `ls_base.py --board nucleo-tcxo
--us-image` sets -17 dBm before Base); Torch / Facet FP through RTK Everywhere's LoRa update pass-through with a
Python data tool (to write).

## D0 fixed (0.3.5); a few checks left

23 Dec: the LoRaSerial Base dropped the E19's PA enable (TXEN) at each hop and raised it only at D0's launch, so
D0's preamble went out while the PA was coming up: D0 was never received near sensitivity. 0.3.5 raises TXEN
when D0 is staged. Over the air at 34 dB: D0/D1/P 4850/4851/4845 over 4880 slots (old Base: D0 0). At 37 dB
(≈ −104 dBm at the connector): 613/616/614, 100 % of RTCM messages. 0.3.2 also switches the transmitter off
after P (the SX1276 kept transmitting until the next hop).

Boards: LoRaSerial 1 (COM42) = 0.3.5, saved as Base (transmits whenever powered: keep its pad on);
LoRaSerial 2 (COM43) = 0.3.4 (the 0.3.5 change is Base-side only; reflash for consistency).

Still to do:
1. DONE 23 Dec (log sa_burst_ch25_20261223_092039): with the 0.3.5 Base every packet is 17.3 ms, P included
   (0.3.1: 50.7 ms, transmitter left on), and D0 -> D1 is 20.0 ms (0.3.1: 19.3 ms, i.e. D0's first ~0.7 ms
   was below the analyser's threshold: the PA coming up). D0 = D1 = P = -70.5 dBm.
2. Reflash LoRaSerial 2 with 0.3.5 (`ls_flash.py --port COM43`), and the Facets / Torch / NUCLEO images with
   0.3.5 when next used (the STM32WL path is unchanged apart from the shared code: rebuild all 8 images).
3. STM32WL: RadioLib sets the RF switch at launch for every packet, and the chip returns to standby after each
   one, so D0, D1 and P take the same path: no D0 difference expected. Confirm with a Facet Base near
   sensitivity (cabled), counting D0/D1/P at a LoRaSerial or Facet Rover.
4. Acquisition: DONE in 0.3.6 (re-acquire on the strongest channel heard in the last 2 min, then rotate
   36, 12, 24, 4, 44, 30 every 5.1 s). 23 Dec, LoRaSerial 2 on 0.3.6, about -102 dBm at the connector:
   8 re-locks after restarts, 0.8-4.3 s on the best known channel (24, 26, 16, 9, 0, 0, 0), and once 10.0 s
   (best channel 23 missed its first dwell, locked on 36 in the second): the rotation works. Still to test:
   re-lock near sensitivity after a real fade.
   LEAKAGE (23 Dec): with the Base's antenna removed the analyser still saw the Base, the Rover never lost lock
   during pad swaps, and its RSSI stayed at -93.5 to -95 dBm whatever the pad (34-43 dB): the signal at the
   Rover is dominated by leakage (Base board / E19 / USB cable / attenuator bodies), not by the antenna path.
   So pads on the Base's antenna cannot take the Rover near sensitivity in this set-up. Find the leak (antenna
   off + 50 ohm load on the chain; then the load straight on the LoRaSerial's connector; then unplug its USB),
   and use distance (Rover further away) or the screened box with the USB isolator (T4-ISO) for weak-signal
   tests. Radiated level is still bounded: the Rover sees about the same with the antenna off as through the
   40 dB path, so the leak is around -25 dBm EIRP, well under the -10 dBm limit.
5. Optional: `AT+RXSTART` (Rover bench control, RAM only) can stay as a diagnostic; default 0.

Where we are: Phase 2 (STM32WL) passed its gate. Phase 3 (LoRaSerial, firmware phase3-0.3.0) passed its first
link test: LoRaSerial 1 Base → LoRaSerial 2 Rover, 25/25 (log `v4/logs/V4LINK_20261218_180445`).

UK rule: radiated power at most -10 dBm EIRP. A LoRaSerial Base at AT+PWR=2 puts out about +14.5 dBm, so:
cabled to another board, the 10 W 30 dB pad on its output first and at least 60 dB in all; on an antenna, a pad
of at least 24.5 dB + the antenna gain (dBi) (at least 30 dB for an antenna up to 5 dBi). A Rover never
transmits. Torch / Facet FP and full-power (`*_US_ONLY`) tests stay cabled / Colorado. Put the Facets in direct connect first (RTK Everywhere serial menu s → h → 17).

Ports (from the Phase 0 flash logs): LoRaSerial 1 = COM42, LoRaSerial 2 = COM43, Facet FPM-T OLED = COM33,
Facet FPX-T e-Paper = COM39. Check them if a board has moved to another USB socket.

Run from the repo folder:

    cd C:\Users\pc235\Documents\SparkX\Facet_Flex\LoRa-lora_hop\LoRa-lora_hop

## 1. LoRaSerial Base → Facet FPM-T Rover (SX1276 → STM32WL): PASS 22 Dec 2026 (V4LINK_20261222_144147)

    python v4\tools\v4_link.py --base loraserial --base-port COM42 --rover fpm-t --rover-port COM33 --pads 60

## 2. Facet FPX-T Base → LoRaSerial Rover (STM32WL → SX1276): PASS 22 Dec 2026 (V4LINK_20261222_145610)

    python v4\tools\v4_link.py --base fpx-t --base-port COM39 --rover loraserial --rover-port COM43 --pads 60

Facet in direct connect (22 Dec): after the Facet has been power-cycled, enter direct connect again and run
with `--flash` (the STM32 starts in its bootloader; programming starts the firmware). The Facets still run the
Phase 2 image (phase2-0.2.0) unless reflashed; the FPM-T now has phase3-0.3.0. Add `--flash` to load the
Phase 3 build (same link code, plus `AT+SERIALSPEED` answering ERROR and the RSSI line in ATI).

## 3. Settings test on LoRaSerial 1: PASS 22 Dec 2026 (V4SAVE_20261222_151332)

    python v4\tools\v4_save.py --board loraserial --port COM42 --pads 60

Checks `AT+MODE=0`, `AT+NET`, `AT+AUTO` and `AT+SERIALSPEED=57600` survive `AT+SAVE` + restart; that a saved
Base starts by itself after power-up (it transmits for a few seconds at minimum drive); then puts the board back
to factory settings (Rover, AUTO 2, 115200).

## 4. By hand on a LoRaSerial: `v4/tools/v4_hand.py` (guided): leds, button, header, rtcm all PASS 22 Dec 2026

Parts, one at a time or `all`. The tool sets each board up, says what to look for and records your y/n answers.

* `leds` (both LoRaSerials through the chain, LoRaSerial 1 at the 30 dB pad): yellow in command mode; green
  sweep while searching and during the Base's 20 s silence; green 1 + blue pulses on the Base; signal bars + blue
  pulses on the Rover; back to the sweep when the Base stops.
* `button` (LoRaSerial 1 on USB): hold under 10 s, green counts 1-2-3, nothing else; hold over 10 s, all LEDs
  flash, factory settings saved, restart.
* `header`: a 3.3 V USB-serial adapter on LoRaSerial 1's header (adapter TX -> header RX, adapter RX -> header TX,
  GND -> GND; not 5 V). Commands over the header, `AT+SERIALSPEED=57600` and back, one-port-at-a-time input.
* `rtcm`: RTCM3 frames from the adapter into LoRaSerial 1's header (Base), out of LoRaSerial 2's USB (Rover), 2 min
  at about 1.2 kB/s: frames delivered, damaged, out of order, delay.

    python v4\tools\v4_hand.py leds   --ls1 COM42 --ls2 COM43 --pads 60
    python v4\tools\v4_hand.py button --ls1 COM42
    python v4\tools\v4_hand.py header --ls1 COM42 --header COMx
    python v4\tools\v4_hand.py rtcm   --ls1 COM42 --ls2 COM43 --header COMx --pads 60

## 5. Re-test with phase3-0.3.1 (22 Dec: serial buffer fix): LoRaSerials PASS 22 Dec 2026 (V4LINK_20261222_161243, V4HAND_20261222_162118)

0.3.0's UARTs had 256-byte (LoRaSerial) and 64-byte (Torch / Facet) transmit buffers instead of 1024, so Rover
output to the LoRaSerial header and to the Facet's GNSS port was cut. Flash 0.3.1 and repeat the RTCM test:

    python v4\tools\v4_link.py --base loraserial --base-port COM42 --rover loraserial --rover-port COM43 --pads 60 --cable-loss 0.8 --flash
    python v4\tools\v4_hand.py rtcm --ls1 COM42 --ls2 COM43 --header COM6 --pads 60

The first flashes both LoRaSerials (and is a link test); the second must now also show no dropped header bytes.
Reflash the Facets with 0.3.1 next time they are used (`--flash`).

## 6. Real RTCM, Septentrio X5 Base → LoRaSerial 1 ~~~ LoRaSerial 2 → X5 Rover, over the air: PASS 22 Dec 2026

LoRaSerial 1 Base at AT+PWR=2 with a 31 dB pad on its stubby antenna (about -16.5 dBm at the connector), LoRaSerial
2 Rover with a stubby antenna, both X5 COM ports at 115200 (the v4 header default). X5 Rover RTK Fixed.
`ls_rover_check.py`: 99 % of the once-a-second messages (1006, 1033, 1074, 1084, 1094, 1124, 1230), 648/650 cells,
RSSI -93 dBm (about -101 dBm at the connector). With a 41 dB pad (-107 dBm at the connector) only about 70 %.

    python v4\tools\ls_base.py --port COM42
    python v4\tools\ls_rover_check.py --rover-port COM43

Finding: in both runs the Rover received **no D0 packets at all** (pkts D0/D1/P = 0/324/325): every D0 cell was
rebuilt from parity, so the link has no spare protection left at that level and any D1 or P loss costs a cell.
D0 did arrive in the cabled tests at strong signal (tests 1, 2, 5). Test 7 finds out why.

## 7. D0 sensitivity: is the first packet after a hop weaker on air, or harder to receive?

D0 is sent 10 ms after each hop, D1 at 30 ms and P at 50 ms, all on the same channel. Suspects:
* transmit side: D0 goes out weaker (the E19's PA / TX switch enable or power ramp not settled for the first
  packet after a hop);
* receive side: the Rover's receiver is not fully settled when D0 starts (restart after the hop, AGC), or it opens
  its receive window slightly late, so D0's preamble is partly missed; harmless at strong signal, decisive near
  sensitivity.

**7a. On the analyser (transmit side): DONE 22 Dec, D0 = D1 = P on the median level. 7 SOLVED 23 Dec: TXEN (see "Start here").** `v4/tools/sa_scan.py --burst CH`: zero span on one channel, 100 ms sweeps
triggered by the signal, so each capture is one visit of the hop sequence with D0, D1 and P side by side; it
reports D0 - D1 in dB. Best cabled, to avoid multipath: LoRaSerial 1 (Base) -> 10 W 30 dB pad -> 20 dB pad ->
analyser RF input (about -35.5 dBm; PreAmp off). The radiated set-up (31 dB pad, stubby antennas) also works.

    python v4\tools\sa_scan.py --sa 192.168.0.213 --burst 25 --captures 10

Same level (within about 1 dB): the problem is on the receive side, go to 7b. D0 weaker: a transmit-side fix
(e.g. enable the PA / TX switch before the hop's PLL lock, or a short dummy preamble), then repeat test 6.

**7b. Cabled pad sweep (receive side).** LoRaSerial 1 Base -> 10 W 30 dB pad -> step pads -> LoRaSerial 2 Rover.
At each step run about 60 s and read the Rover's `AT+STAT?` `pkts(D0/D1/P)`. Steps for the level at the Rover's
connector (+14.5 dBm - pads - cables, about 0.8 dB of cables): 60 dB (-46 dBm), 80, 90, 95, 100, 105, 108, 110,
112 and 114 dB (about -101 dBm, the most the pad set allows: 30 + 20 + 20 + 10 + 10 + 6 + 6 + 3 + 3 + 2 + 2 + 1 + 1).
Plot D0, D1 and P received against level: the gap between where D0 and D1 fall away is D0's sensitivity penalty.
A tool to step through this (prompting for each pad total, recording the counters) can be written first.

## 8. Analyser waterfall (any time the link is running): DONE 22 Dec, all 50 channels, evenly used

22 Dec (antennas, 31 dB pad): 50/50 channels within 5 s; level falls 7.5 dB from 902 to 926 MHz (Base output +
stubby antennas: check the Base cabled); UK mobile downlink from 925 MHz overlaps channels 46-49; a steady
signal at 899.93 MHz (outside the band). Install matplotlib for the live window (done).


`v4/tools/sa_scan.py`: live waterfall of the span set on the analyser, with which of the 50 channels are heard
(should be all 50 within a minute or two), their peak levels, and any steady signal that is not the link (UK
RFID readers use 915-921 MHz).

    python v4\tools\sa_scan.py --sa 192.168.0.213 --seconds 120

## Later

- T4-ISO isolated sensitivity rerun when the Icron fibre USB link arrives (`Phase0/T4-ISO_Sensitivity_Procedure.md`).
  The T4 tool changes listed there are to be made first.
- SparkFun Colorado after Christmas: US1 (power cap), US2, US3 with the `*_US_ONLY` images.
- Open questions for Paul:
  - Should the firmware report RSSI at the connector (subtract about 9 dB on Torch / Facet FP, 8 dB on LoRaSerial)?
    The bench tools would change to match.
- Not done yet: a watchdog on any board; pairing (v4.1).
- Restore the normal firmware on the boards at the end.
