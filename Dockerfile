# RTK LoRa v4: compiles the US firmware images with arduino-cli (no STM32CubeCLT and no passphrase needed).
#
#   docker build -t rtk_lora_v4 .
#   docker create --name=rtk_lora_v4_out rtk_lora_v4:latest
#   docker cp rtk_lora_v4_out:/ci_out .
#   docker container rm rtk_lora_v4_out
#
# /ci_out holds one folder per artifact: LoRaSerial, NUCLEO, Torch_FacetFP (see v4/RTK_LoRa/build.sh ci-us).
# The toolchain is pinned to the versions the images were bench-tested with (December 2026).

FROM ubuntu:24.04 AS upstream

ARG DEBIAN_FRONTEND=noninteractive
ARG ARDUINO_CLI_VERSION=1.6.0
ARG STM32_CORE=STMicroelectronics:stm32@3.1.0
ARG ARDUINO_SAMD_CORE=arduino:samd@1.8.13
# SparkFun SAMD boards (LoRaSerial) from the sparkfun/Arduino_Boards repo source, as bench-tested:
# commit b2ccf64, folder sparkfun/samd (platform.txt version 1.6.0, which is not in the Boards Manager index)
ARG SPARKFUN_BOARDS_COMMIT=b2ccf64
# RadioLib 8.0.0 as bench-tested: commit b79d343 ("[SX127x] Fix use of private member")
ARG RADIOLIB_COMMIT=b79d343

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        ca-certificates \
        curl \
        git \
        python3 \
        zip \
        unzip \
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*

# arduino-cli
RUN curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh \
        | BINDIR=/usr/local/bin sh -s ${ARDUINO_CLI_VERSION} \
    && arduino-cli version

# Board cores: STM32 and Arduino SAMD from the Boards Manager (Arduino SAMD supplies the toolchain the
# SparkFun boards use)
RUN arduino-cli config init \
    && arduino-cli config add board_manager.additional_urls https://github.com/stm32duino/BoardManagerFiles/raw/main/package_stmicroelectronics_index.json \
    && arduino-cli core update-index \
    && arduino-cli core install ${ARDUINO_SAMD_CORE} \
    && arduino-cli core install ${STM32_CORE} \
    && arduino-cli core list

# SparkFun SAMD boards as a sketchbook hardware folder (FQBN SparkFun:samd:LoRaSerial), pinned
RUN git clone --filter=blob:none --no-checkout https://github.com/sparkfun/Arduino_Boards.git /tmp/sf_boards \
    && cd /tmp/sf_boards \
    && git sparse-checkout init --cone \
    && git sparse-checkout set sparkfun/samd \
    && git checkout ${SPARKFUN_BOARDS_COMMIT} \
    && mkdir -p /root/Arduino/hardware/SparkFun \
    && cp -r sparkfun/samd /root/Arduino/hardware/SparkFun/samd \
    && rm -rf /tmp/sf_boards \
    && grep "^version=" /root/Arduino/hardware/SparkFun/samd/platform.txt \
    && arduino-cli board listall SparkFun:samd | grep -i loraserial

# RadioLib, pinned
RUN mkdir -p /root/Arduino/libraries \
    && git clone https://github.com/jgromes/RadioLib.git /root/Arduino/libraries/RadioLib \
    && cd /root/Arduino/libraries/RadioLib \
    && git checkout ${RADIOLIB_COMMIT} \
    && grep "^version=" library.properties

# ===========================================================================================

# Add the source and build the US images
FROM upstream AS deployment

ADD . /src

# (sed: a Windows checkout may have given build.sh CRLF line endings)
RUN cd /src/v4/RTK_LoRa \
    && sed -i 's/\r$//' build.sh \
    && chmod +x build.sh \
    && RADIOLIB=/root/Arduino/libraries/RadioLib ./build.sh ci-us \
    && cp -r ci_out /ci_out

# ===========================================================================================

# Output stage: just the packaged images
FROM deployment AS output

CMD ["sh", "-c", "ls -lR /ci_out"]
