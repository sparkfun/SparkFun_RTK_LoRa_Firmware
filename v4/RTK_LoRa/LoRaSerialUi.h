/**
 * @file LoRaSerialUi.h
 * @brief LoRaSerial LEDs and "train" button (Phase 3). Compiled for RTK_BOARD_LORASERIAL only.
 *
 * LEDs (pins from the SparkFun LoRaSerial firmware, Arch_SAMD.h):
 *   Blue      a 50 ms pulse on each packet sent (Base) or received (Rover); driven by LinkEngine.
 *   Yellow    host serial: on in command mode; a short pulse on each burst of data in data mode.
 *   Green 1-4 Rover locked: signal bars from the RSSI at the connector (reported RSSI - 8 dB for the
 *             E19's LNA): 4 at -70 dBm or more, 3 to -85, 2 to -95, 1 below.
 *             Rover searching, or Base in its 20 s start-up silence: a back-and-forth sweep.
 *             Base transmitting: green 1 on.
 *             Command mode: off. Radio disabled (wrong board variant or radio fault): all four blink.
 *
 * Button (active low): while held, green bars count up (1 bar to 3 s, 2 to 6 s, 3 to 10 s).
 * Released before 10 s: nothing in v4.0 (3 s and 6 s are kept for pairing in v4.1, as the original
 * LoRaSerial firmware used them for training). Held 10 s: all LEDs flash and the board returns to factory
 * settings (Rover, minimum drive, AT+AUTO=2), saves them and restarts.
 */
#pragma once

#include "BoardConfig.h"

#if defined(RTK_HAS_LORASERIAL_UI)

struct UiState
{
    bool commandMode = true;
    bool running = false;
    bool base = false;
    bool baseWaiting = false;
    bool locked = false;
    float rssiDbm = 0;
    bool radioDisabled = false;
};

enum class ButtonEvent : uint8_t
{
    None,
    FactoryReset
};

class LoRaSerialUi
{
  public:
    static constexpr uint32_t kFactoryResetMs = 10000;

    void begin();
    /** Note host serial traffic (yellow pulse in data mode). */
    void serialActivity(uint32_t nowMs) { _yellowUntil = nowMs + 30; }
    /** Update the LEDs and read the button; call every loop. */
    ButtonEvent service(uint32_t nowMs, const UiState &state);
    /** Signal bars (0-4) for a reported RSSI; public for ATI. */
    static uint8_t bars(float reportedRssiDbm);

  private:
    void setGreen(uint8_t mask);
    void flashAll(uint8_t times);

    uint32_t _yellowUntil = 0;
    uint32_t _lastUpdate = 0;
    uint32_t _pressStart = 0;
    uint32_t _debounceStart = 0;
    bool _rawPressed = false;
    bool _pressed = false;
    uint8_t _sweep = 0;
    bool _sweepUp = true;
    uint32_t _lastSweep = 0;
};

#endif
