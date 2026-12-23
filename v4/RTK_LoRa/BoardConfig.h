/**
 * @file BoardConfig.h
 * @brief Pin maps, RF front ends, ports and power limits for each v4 board.
 *
 * Select one board with a -D flag:
 *   -DRTK_BOARD_TORCH_FACET_FP     SparkFun RTK Torch and SparkPNT Facet FP: one image for both (the radio
 *                                  hardware is identical; RTK Everywhere sends AT+DPRT=1 on Torch, =0 on Facet FP)
 *   -DRTK_BOARD_TORCH              SparkFun RTK Torch only (factory AT+DPRT=1)
 *   -DRTK_BOARD_FACET_FP           SparkPNT Facet FP only (factory AT+DPRT=0)
 *   -DRTK_BOARD_NUCLEO_WL55JC1     ST NUCLEO-WL55JC1 (add -DRTK_NUCLEO_XTAL for the crystal-modified board)
 *   -DRTK_BOARD_LORASERIAL         SparkFun LoRaSerial
 *
 * Power cap: -DRTK_PWR_CAP_DBM=<n> limits AT+PWR (and saved settings) in an image. UK bench images use
 * -17 (the minimum), so nothing, including RTK Everywhere's own AT+PWR=<gain>, can raise the drive.
 * Factory power: -DRTK_DEFAULT_PWR_DBM=<n> sets the factory AT+PWR (default: the board's minimum). The US
 * images built on GitHub (build.sh ci-us) use the board's maximum drive.
 * Header baud (LoRaSerial): -DRTK_DEFAULT_SERIAL_SPEED=<baud> sets the factory AT+SERIALSPEED (default 115200;
 * the US images built on GitHub use 57600, as the original LoRaSerial firmware).
 *
 * Torch / Facet FP: RTK_Torch_Schematic_v2.1 (pages 2, 8) and Flex_RTK_MotherBoard_sch_v2.2 (pages 9, 10).
 *   PB6 = CTL1 (TR), PB7 = CTL2 (EN), PB8 = CTL3 (BYP) of the SKY65313-21; VPC fixed at 2.25 V.
 *   RFO_LP drives the PA; 32 MHz crystal (trim 0x00, Phase 0); 32.768 kHz LSE.
 *   UART2 PA2/PA3: commands (and data with AT+DPRT=1). UART1 PA9/PA10: data with AT+DPRT=0 (Facet FP GNSS).
 *   PB2 = LoRa_STATUS_OUT to the ESP32 (pulsed on radio activity, as v3).
 */
#pragma once

#if defined(RTK_HOST_SIM)
// Host simulation of the link engine (v4/tests/sim): no Arduino, no RadioLib.
#include "sim_board.h"
#else

#include <Arduino.h>
#include <RadioLib.h>
#include <RtkLoraCore.h>

#if defined(RTK_BOARD_TORCH) || defined(RTK_BOARD_FACET_FP) || defined(RTK_BOARD_TORCH_FACET_FP)

#define RTK_RADIO_STM32WL 1
#if defined(RTK_BOARD_TORCH)
#define RTK_BOARD_NAME "SparkFun RTK Torch (STM32WLE5CC + SKY65313-21)"
#define RTK_DEFAULT_DPRT 1 ///< data on UART2, shared with commands
#elif defined(RTK_BOARD_FACET_FP)
#define RTK_BOARD_NAME "SparkPNT Facet FP (STM32WLE5CC + SKY65313-21)"
#define RTK_DEFAULT_DPRT 0 ///< data on UART1 (GNSS), commands on UART2
#else
#define RTK_BOARD_NAME "SparkFun RTK Torch / SparkPNT Facet FP (STM32WLE5CC + SKY65313-21)"
// RTK Everywhere (LoRa.ino, loraSetupCommon) sends AT+DPRT before AT+TRANS for LoRa firmware >= 3.0.0:
// 0 on Facet FP (data on UART1, the GNSS), 1 on Torch. The factory value is the Torch's: UART2, shared with
// commands, which is also what direct-connect / pass-through bench use needs on either board.
#define RTK_DEFAULT_DPRT 1
#endif
#define RTK_XTAL_TRIM 0x00
#define RTK_TCXO RadioLibTCXOVoltage_t::VoltageNone
#define RTK_STATUS_PIN PB2
#define RTK_UART_A_RX PA_3 ///< UART2: command port
#define RTK_UART_A_TX PA_2
#define RTK_UART_B_RX PA_10 ///< UART1: data port when AT+DPRT=0
#define RTK_UART_B_TX PA_9
#define RTK_HAS_DPRT 1
#define RTK_MIN_POWER_DBM -17
#define RTK_MAX_POWER_DBM 14 ///< RFO_LP limit; the conducted cap (<= 30 dBm) comes from US1
#define RTK_DEFAULT_AUTO 0   ///< RTK Everywhere always sends AT+TRANS
#define RTK_RSSI_HIGH_DB 9   ///< SKY65313-21 receive path: reported RSSI about 9 dB above the connector (18 Dec 2026)

static const uint32_t rtkRfSwitchPins[] = {PB6, PB7, PB8, RADIOLIB_NC, RADIOLIB_NC};
static const Module::RfSwitchMode_t rtkRfSwitchTable[] = {
    {STM32WLx::MODE_IDLE, {LOW, LOW, LOW}},     // PA module shut down
    {STM32WLx::MODE_RX, {LOW, HIGH, LOW}},      // receive through the LNA
    {STM32WLx::MODE_TX_LP, {HIGH, HIGH, HIGH}}, // transmit through the PA
    END_OF_MODE_TABLE,
};

#elif defined(RTK_BOARD_NUCLEO_WL55JC1)

#define RTK_RADIO_STM32WL 1
#if defined(RTK_NUCLEO_XTAL)
#define RTK_BOARD_NAME "ST NUCLEO-WL55JC1 (X3 crystal HSE, UM2592 6.5.1)"
#define RTK_TCXO RadioLibTCXOVoltage_t::VoltageNone
#define RTK_XTAL_TRIM 0x12 ///< Phase 0 T1b: -826 Hz at 915 MHz
#else
#define RTK_BOARD_NAME "ST NUCLEO-WL55JC1 (X4 TCXO HSE)"
#define RTK_TCXO RadioLibTCXOVoltage_t::Voltage1V7
#endif
#define RTK_STATUS_PIN LED_GREEN
#define RTK_UART_A_RX PA_3 ///< LPUART1: ST-LINK virtual COM port, commands and data
#define RTK_UART_A_TX PA_2
#define RTK_HAS_DPRT 0
#define RTK_DEFAULT_DPRT 0
#define RTK_MIN_POWER_DBM -17
#define RTK_MAX_POWER_DBM 14
#define RTK_DEFAULT_AUTO 2 ///< gateway board: start on its own after 2 s

static const uint32_t rtkRfSwitchPins[] = {PC3, PC4, PC5, RADIOLIB_NC, RADIOLIB_NC};
static const Module::RfSwitchMode_t rtkRfSwitchTable[] = {
    {STM32WLx::MODE_IDLE, {LOW, LOW, LOW}},
    {STM32WLx::MODE_RX, {HIGH, HIGH, LOW}},
    {STM32WLx::MODE_TX_LP, {HIGH, HIGH, HIGH}},
    {STM32WLx::MODE_TX_HP, {HIGH, LOW, HIGH}},
    END_OF_MODE_TABLE,
};

#elif defined(RTK_BOARD_LORASERIAL)

#define RTK_RADIO_SX1276 1
#define RTK_BOARD_NAME "SparkFun LoRaSerial (SAMD21 + E19-915M30S)"
#define RTK_STATUS_PIN 31 ///< blue LED: pulses on each packet sent or received
#define RTK_HAS_DPRT 0
#define RTK_DEFAULT_DPRT 0
#define RTK_MIN_POWER_DBM 2 ///< SX1276 PA_BOOST into the E19 PA: about +14.5 dBm out (Phase 0)
#define RTK_MAX_POWER_DBM 20
#define RTK_DEFAULT_AUTO 2
// Pins from SparkFun_LoRaSerial Firmware/LoRaSerial/Arch_SAMD.h (samdBeginBoard).
#define RTK_PIN_CS 5
#define RTK_PIN_DIO0 7
#define RTK_PIN_DIO1 10
#define RTK_PIN_RST 6
#define RTK_PIN_TXEN 2
#define RTK_PIN_RXEN 3
#define RTK_HAS_LORASERIAL_UI 1
#define RTK_PIN_LED_YELLOW A5 ///< host serial: on in command mode, pulses on data in data mode
#define RTK_PIN_LED_GREEN1 A3 ///< green 1-4: Rover signal bars, searching / start-up pattern, button timer
#define RTK_PIN_LED_GREEN2 A4
#define RTK_PIN_LED_GREEN3 8
#define RTK_PIN_LED_GREEN4 9
#define RTK_PIN_BUTTON 4      ///< "train" button, active low (pairing in v4.1; 10 s hold = factory reset)
#ifndef RTK_DEFAULT_SERIAL_SPEED
#define RTK_DEFAULT_SERIAL_SPEED 115200 ///< Serial1 (header) factory baud; AT+SERIALSPEED changes it
#endif
#define RTK_PIN_RTS 38        ///< PA13 to the host's CTS: held low (ready); flow control is not used
#define RTK_PIN_CTS 30        ///< PB22 from the host's RTS: ignored
#define RTK_PIN_BOARD_ID A2   ///< resistor divider: 1.64 V = 915 MHz, 2.20 V = 433 MHz, 2.48 V = 868 MHz
#define RTK_RSSI_HIGH_DB 8    ///< the E19's LNA: reported RSSI reads about 8 dB above the connector (Phase 0)

#else
#error "Select a board: -DRTK_BOARD_TORCH, -DRTK_BOARD_FACET_FP, -DRTK_BOARD_NUCLEO_WL55JC1 or -DRTK_BOARD_LORASERIAL"
#endif

#ifndef RTK_RSSI_HIGH_DB
#define RTK_RSSI_HIGH_DB 0 ///< NUCLEO: no front end, RSSI is at the connector
#endif

#ifndef RTK_DEFAULT_SERIAL_SPEED
#define RTK_DEFAULT_SERIAL_SPEED 0 ///< STM32WL boards: UART speeds are fixed at 115200 (RTK Everywhere)
#endif

/// Image power cap (AT+PWR and saved settings are clamped to it).
#ifndef RTK_PWR_CAP_DBM
#define RTK_PWR_CAP_DBM RTK_MAX_POWER_DBM
#endif
#define RTK_IMAGE_MAX_DBM (RTK_PWR_CAP_DBM < RTK_MAX_POWER_DBM ? RTK_PWR_CAP_DBM : RTK_MAX_POWER_DBM)

/// Factory AT+PWR: the minimum unless the image says otherwise (raise it deliberately).
#ifndef RTK_DEFAULT_PWR_DBM
#define RTK_DEFAULT_PWR_DBM RTK_MIN_POWER_DBM
#endif
static_assert(RTK_DEFAULT_PWR_DBM >= RTK_MIN_POWER_DBM && RTK_DEFAULT_PWR_DBM <= RTK_IMAGE_MAX_DBM,
              "RTK_DEFAULT_PWR_DBM must lie between the board's minimum and the image's power cap");

/// Host simulation hook (advances the simulated clock by the cost of a crypto call); nothing on a board.
#define RTK_SIM_COST(us) do { } while (0)

/// SAMD21: AES-GCM is too slow to run between packets; seal a slot ahead, open in the quiet part.
#if defined(RTK_RADIO_SX1276)
#define RTK_DEFER_CRYPTO 1
#else
#define RTK_DEFER_CRYPTO 0
#endif

/** The board profile handed to the core. */
inline const rtklora::BoardProfile &boardProfile()
{
    static const rtklora::BoardProfile p = {
        RTK_BOARD_NAME,
        RTK_MIN_POWER_DBM,
        RTK_IMAGE_MAX_DBM,
        RTK_DEFAULT_PWR_DBM, // factory AT+PWR
        RTK_DEFAULT_AUTO,
        RTK_DEFAULT_DPRT,
        RTK_HAS_DPRT != 0,
        910000, // factory AT+FRQ: RTK Everywhere's default LoRa Coordination Frequency, so both use network E374
        RTK_DEFAULT_SERIAL_SPEED,
    };
    return p;
}

#endif // RTK_HOST_SIM
