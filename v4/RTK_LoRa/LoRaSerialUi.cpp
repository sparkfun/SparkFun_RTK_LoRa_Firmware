#include "LoRaSerialUi.h"

#if defined(RTK_HAS_LORASERIAL_UI)

namespace {
const uint8_t kGreen[4] = {RTK_PIN_LED_GREEN1, RTK_PIN_LED_GREEN2, RTK_PIN_LED_GREEN3, RTK_PIN_LED_GREEN4};
constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kSweepStepMs = 150;
} // namespace

void LoRaSerialUi::begin()
{
    for (uint8_t i = 0; i < 4; ++i)
    {
        pinMode(kGreen[i], OUTPUT);
        digitalWrite(kGreen[i], LOW);
    }
    pinMode(RTK_PIN_LED_YELLOW, OUTPUT);
    digitalWrite(RTK_PIN_LED_YELLOW, LOW);
    pinMode(RTK_PIN_BUTTON, INPUT_PULLUP);
}

void LoRaSerialUi::setGreen(uint8_t mask)
{
    for (uint8_t i = 0; i < 4; ++i)
        digitalWrite(kGreen[i], (mask >> i) & 1 ? HIGH : LOW);
}

void LoRaSerialUi::flashAll(uint8_t times)
{
    for (uint8_t t = 0; t < times; ++t)
    {
        setGreen(0x0F);
        digitalWrite(RTK_PIN_LED_YELLOW, HIGH);
        digitalWrite(RTK_STATUS_PIN, HIGH);
        delay(150);
        setGreen(0);
        digitalWrite(RTK_PIN_LED_YELLOW, LOW);
        digitalWrite(RTK_STATUS_PIN, LOW);
        delay(150);
    }
}

uint8_t LoRaSerialUi::bars(float reportedRssiDbm)
{
    const float atConnector = reportedRssiDbm - RTK_RSSI_HIGH_DB;
    if (reportedRssiDbm == 0)
        return 0; // nothing received yet
    if (atConnector >= -70)
        return 4;
    if (atConnector >= -85)
        return 3;
    if (atConnector >= -95)
        return 2;
    return 1;
}

ButtonEvent LoRaSerialUi::service(uint32_t nowMs, const UiState &s)
{
    // ---- button, debounced
    const bool raw = digitalRead(RTK_PIN_BUTTON) == LOW;
    if (raw != _rawPressed)
    {
        _rawPressed = raw;
        _debounceStart = nowMs;
    }
    if (raw != _pressed && nowMs - _debounceStart >= kDebounceMs)
    {
        _pressed = raw;
        if (_pressed)
            _pressStart = nowMs;
        // Released: nothing to do in v4.0 (pairing is v4.1).
    }
    if (_pressed && nowMs - _pressStart >= kFactoryResetMs)
    {
        flashAll(3);
        _pressed = false;
        return ButtonEvent::FactoryReset;
    }

    if (nowMs - _lastUpdate < 10)
        return ButtonEvent::None;
    _lastUpdate = nowMs;

    // ---- yellow: command mode on, data mode pulses
    const bool yellow = s.commandMode || static_cast<int32_t>(_yellowUntil - nowMs) > 0;
    digitalWrite(RTK_PIN_LED_YELLOW, yellow ? HIGH : LOW);

    // ---- green
    if (_pressed)
    {
        const uint32_t held = nowMs - _pressStart;
        setGreen(held < 3000 ? 0x01 : held < 6000 ? 0x03 : 0x07);
        return ButtonEvent::None;
    }
    if (s.radioDisabled)
    {
        setGreen((nowMs / 500) & 1 ? 0x0F : 0x00);
        return ButtonEvent::None;
    }
    if (s.commandMode || !s.running)
    {
        setGreen(0);
        return ButtonEvent::None;
    }
    const bool searching = s.base ? s.baseWaiting : !s.locked;
    if (searching)
    {
        if (nowMs - _lastSweep >= kSweepStepMs)
        {
            _lastSweep = nowMs;
            if (_sweepUp)
            {
                if (++_sweep >= 3)
                    _sweepUp = false;
            }
            else if (_sweep == 0 || --_sweep == 0)
                _sweepUp = true;
        }
        setGreen(static_cast<uint8_t>(1u << _sweep));
        return ButtonEvent::None;
    }
    if (s.base)
    {
        setGreen(0x01);
        return ButtonEvent::None;
    }
    const uint8_t n = bars(s.rssiDbm);
    setGreen(static_cast<uint8_t>((1u << n) - 1));
    return ButtonEvent::None;
}

#endif
