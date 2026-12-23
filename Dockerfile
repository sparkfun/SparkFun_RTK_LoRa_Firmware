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
ARG SPARKFUN_SAMD_CORE=SparkFun:samd@1.6.0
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

# Board cores (the SparkFun SAMD core needs the Arduino SAMD core for its toolchain)
RUN arduino-cli config init \
    && arduino-cli config add board_manager.additional_urls https://github.com/stm32duino/BoardManagerFiles/raw/main/package_stmicroelectronics_index.json \
    && arduino-cli config add board_manager.additional_urls https://raw.githubusercontent.com/sparkfun/Arduino_Boards/main/IDE_Board_Manager/package_sparkfun_index.json \
    && arduino-cli core update-index \
    && arduino-cli core install ${ARDUINO_SAMD_CORE} \
    && arduino-cli core install ${SPARKFUN_SAMD_CORE} \
    && arduino-cli core install ${STM32_CORE} \
    && arduino-cli core list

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
