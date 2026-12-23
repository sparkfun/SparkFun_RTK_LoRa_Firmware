#!/bin/bash
# Builds the RTK LoRa v4 images into ./images.
#   ./build.sh          all eight bench images (UK_CABLED and US_ONLY)
#   ./build.sh ci-us    the US images for GitHub (Dockerfile / non-release-build.yml): factory AT+PWR at the
#                       board's maximum, LoRaSerial header at 57600; packaged into ./ci_out/<group>/ for the
#                       three artifacts (LoRaSerial, NUCLEO, Torch_FacetFP). Needs arduino-cli with STMicroelectronics:stm32 3.1.0,
# arduino:samd 1.8.13 + the SparkFun SAMD boards from github.com/sparkfun/Arduino_Boards at b2ccf64 (folder sparkfun/samd, copied to ~/Arduino/hardware/SparkFun/samd; board SparkFun:samd:LoRaSerial), and RadioLib 8.0.0 (RADIOLIB=path).
#
# UK_CABLED images cap AT+PWR at -17 (the minimum): for Paul's bench, always into attenuators.
# US_ONLY images allow the board's full drive (cap 14 until the Colorado US1 sweep sets the real cap).
set -e
cd "$(dirname "$0")"
[ -n "$ARDUINO_CLI_DIR" ] && export PATH=$ARDUINO_CLI_DIR:$PATH
RADIOLIB=${RADIOLIB:-$HOME/Arduino/libraries/RadioLib}
CORE=$(cd ../libraries/RTK_LoRa_Core && pwd)
CTAGS=${CTAGS:-$(ls -d "$HOME"/.arduino15/packages/builtin/tools/ctags/* 2>/dev/null | tail -1)}
build() { # name fqbn flags...
  local name=$1 fqbn=$2; shift 2
  local flags="$* -DSERIAL_TX_BUFFER_SIZE=1024 -DSERIAL_RX_BUFFER_SIZE=1024"
  # --clean: never reuse a cached core. A core compiled without these -D flags keeps the default serial buffers
  # (64 bytes on STM32, 256 on SAMD) inside the core's own code, whatever the sketch sees (found 22 Dec 2026).
  rm -f "build/$name/RTK_LoRa.ino.elf"
  local ctags_prop=()
  [ -n "$CTAGS" ] && ctags_prop=(--build-property "runtime.tools.ctags.path=$CTAGS")
  arduino-cli compile --clean --fqbn "$fqbn" --library "$RADIOLIB" --library "$CORE" "${ctags_prop[@]}" \
    --build-property "compiler.cpp.extra_flags=$flags" --build-property "compiler.c.extra_flags=$flags" \
    --warnings default --output-dir "build/$name" . 2>&1 | grep -E "[Ee]rror|warning:|Sketch uses|Global variables" | \
    grep -v "changing start of section" || true
  # a failed compile must not leave the old image looking new (found 23 Dec 2026)
  [ -f "build/$name/RTK_LoRa.ino.elf" ] || { echo "$name: BUILD FAILED" >&2; exit 1; }
  mkdir -p images
  check_buffers "build/$name/RTK_LoRa.ino.elf" "$name"
  for ext in bin hex elf; do cp "build/$name/RTK_LoRa.ino.$ext" "images/RTK_LoRa_v4_$name.$ext"; done
}
# The serial transmit buffer the core's own code uses must be 1024 bytes: look at Uart::availableForWrite.
check_buffers() { # elf name
  local od
  od=$(find "$HOME/.arduino15" -name arm-none-eabi-objdump | head -1)
  local fn
  fn=$("$od" -d -C "$1" | awk '/<Uart::availableForWrite\(\)>:/,/^$/')
  # 1024-byte buffer: SAMD calls RingBufferN<1024>; STM32 computes 1023 (as #1023, or #1020 then +3).
  # The defaults show as RingBufferN<256> (SAMD) or #63 (STM32, 64 bytes).
  if echo "$fn" | grep -q "RingBufferN<1024>\|#1023\|#1020\|0x3ff\|0x3fc" && ! echo "$fn" | grep -q "RingBufferN<256>\|#63\b"; then
    echo "$2: serial TX buffer 1024 (checked)"
  else
    echo "$2: SERIAL TX BUFFER IS NOT 1024 - the core was not rebuilt with the flags" >&2
    echo "$fn" >&2
    exit 1
  fi
}
GEN="STMicroelectronics:stm32:GenWL:pnum=GENERIC_WLE5CCUX"
NUC="STMicroelectronics:stm32:Nucleo_64:pnum=NUCLEO_WL55JC1"
LS="SparkFun:samd:LoRaSerial"

if [ "$1" = "ci-us" ]; then
  TAG=$(sed -n 's/.*kFirmwareTag = "\(.*\)";.*/\1/p' Firmware.cpp)
  # Full drive by default (US, FCC 15.247: up to 1 W conducted). LoRaSerial: AT+PWR=20, about +28 dBm out of
  # the E19-915M30S (Phase 0). Torch / Facet FP: AT+PWR=14 into the SKY65313-21 PA (conducted level to be
  # confirmed by the Colorado US1 sweep). NUCLEO: AT+PWR=14 is +14 dBm (no PA on the board).
  build LoRaSerial_US          "$LS"  -DRTK_BOARD_LORASERIAL -DSERIAL_BUFFER_SIZE=1024 -DRTK_DEFAULT_PWR_DBM=20 -DRTK_DEFAULT_SERIAL_SPEED=57600
  build NUCLEO_WL55JC1_TCXO_US "$NUC" -DRTK_BOARD_NUCLEO_WL55JC1 -DRTK_DEFAULT_PWR_DBM=14
  build NUCLEO_WL55JC1_XTAL_US "$NUC" -DRTK_BOARD_NUCLEO_WL55JC1 -DRTK_NUCLEO_XTAL -DRTK_DEFAULT_PWR_DBM=14
  build TorchFacetFP_US        "$GEN" -DRTK_BOARD_TORCH_FACET_FP -DRTK_DEFAULT_PWR_DBM=14
  rm -rf ci_out
  pack() { # group readme-text images...
    local group=$1 text=$2; shift 2
    mkdir -p "ci_out/$group"
    for n in "$@"; do
      for ext in bin hex elf; do cp "images/RTK_LoRa_v4_$n.$ext" "ci_out/$group/RTK_LoRa_v4_${n}_${TAG}.$ext"; done
    done
    printf '%b' "RTK LoRa v4 ($TAG), US build: FCC 47 CFR 15.247 FHSS, 902-928 MHz, 50 channels.\n$text\n" \
      "Every unit starts as a Rover (AT+MODE=1), which never transmits; AT+MODE=0 + AT+SAVE makes a Base.\n" \
      "FULL POWER BY DEFAULT: for use in the USA. Anywhere else, set AT+PWR to a level that is legal there\n" \
      "(and AT+SAVE) BEFORE making a unit a Base.\n" > "ci_out/$group/README.txt"
  }
  pack LoRaSerial "SparkFun LoRaSerial (SAMD21 + E19-915M30S). Factory: AT+PWR=20 (about +28 dBm), header 57600 baud.\nFlash the .bin at 0x2000 through the SAM-BA bootloader (1200-baud touch), e.g. v4/tools/ls_flash.py --us-only." LoRaSerial_US
  pack NUCLEO "ST NUCLEO-WL55JC1. Factory: AT+PWR=14 (+14 dBm), LPUART1 (ST-LINK VCP) 115200 baud.\nTCXO = stock board (X4 TCXO); XTAL = board modified for the X3 crystal (UM2592 6.5.1)." NUCLEO_WL55JC1_TCXO_US NUCLEO_WL55JC1_XTAL_US
  pack Torch_FacetFP "SparkFun RTK Torch and SparkPNT Facet FP (STM32WLE5CC + SKY65313-21): one image for both. Factory: AT+PWR=14\ninto the PA (conducted level to be confirmed), AT+DPRT=1 (data on UART2), UARTs 115200 baud. RTK Everywhere sends\nAT+DPRT=0 on a Facet FP (data on UART1, the GNSS) and AT+DPRT=1 on a Torch. Flash through RTK Everywhere's\nLoRa update mode." TorchFacetFP_US
  ls -laR ci_out
  exit 0
fi

# Torch and Facet FP share one image (RTK Everywhere sets AT+DPRT for each board)
build TorchFacetFP_UK_CABLED "$GEN" -DRTK_BOARD_TORCH_FACET_FP -DRTK_PWR_CAP_DBM=-17
build TorchFacetFP_US_ONLY   "$GEN" -DRTK_BOARD_TORCH_FACET_FP
build NUCLEO_WL55JC1_TCXO "$NUC" -DRTK_BOARD_NUCLEO_WL55JC1
build NUCLEO_WL55JC1_XTAL "$NUC" -DRTK_BOARD_NUCLEO_WL55JC1 -DRTK_NUCLEO_XTAL
# LoRaSerial: SERIAL_BUFFER_SIZE sets the SAMD core's UART buffers (Serial1 output to the GNSS / host).
# UK_CABLED caps AT+PWR at 2, the minimum drive: still about +14.5 dBm out of the E19, so always through
# the 10 W 30 dB pad first. US_ONLY allows the full 2-20 (about +14.5 to +28 dBm).
build LoRaSerial_UK_CABLED "$LS" -DRTK_BOARD_LORASERIAL -DRTK_PWR_CAP_DBM=2 -DSERIAL_BUFFER_SIZE=1024
build LoRaSerial_US_ONLY   "$LS" -DRTK_BOARD_LORASERIAL -DSERIAL_BUFFER_SIZE=1024
ls -la images
