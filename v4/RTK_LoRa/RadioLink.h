/**
 * @file RadioLink.h
 * @brief RadioLib transport for the 255-byte long frame (rtklora::LinkRadio), from the Phase 0 spike.
 *
 * Carries every Phase 0 radio fix (see the Phase 0 report, "Problems found and fixed"):
 * - SX126x / STM32WL: setFrequency(hz, true) on hops; image calibration runs once at begin().
 * - SX126x: standby in STDBY_XOSC so a TCXO stays powered between packets.
 * - SX1276: 255 bytes streamed through the 64-byte FIFO (threshold 31), staged from FSTX with the PLL
 *   locked; RSSI read from the register mid-packet; re-armed by AutoRestartRxMode, not startReceive().
 */
#pragma once

#include "BoardConfig.h"

class RadioLink : public rtklora::LinkRadio
{
  public:
    bool begin(int8_t power) override;
    bool setPower(int8_t power) override;
    bool tune(uint32_t frequencyHz) override;
    bool stage(const uint8_t *packet) override;
    bool launch() override;
    int pollTransmit() override;
    bool startReceive() override;
    bool rearmReceive() override;
    int pollReceive(uint8_t *packet, float &rssiDbm) override;
    void standby() override;

    /** RadioLib code from the last begin() (0 = OK). */
    int16_t initCode() const { return _init; }
    bool ok() const { return _init == RADIOLIB_ERR_NONE; }
    /** Oscillator in use (RadioLib falls back to the crystal if a TCXO does not start). */
    bool usingTcxo() const;
    /** Crystal trim registers (STM32WL), or -1. */
    int trimXta();
    int trimXtb();
    /** One byte of radio noise (RadioLib randomByte(): RSSI LSBs, about 10 ms; leaves the radio in standby). */
    uint8_t noiseByte();

  private:
    int16_t _init = -1;
    size_t _offset = 0;
    uint8_t _rxLength = 0;
    const uint8_t *_tx = nullptr;
    uint8_t _rssiRaw = 0;
};
