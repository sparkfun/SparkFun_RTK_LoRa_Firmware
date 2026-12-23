/**
 * @file Platform.h
 * @brief What a board must provide to run the core (implemented in Phase 2 and 3).
 *
 * The core never touches hardware. A board sketch implements these interfaces, plus
 * SettingsStorage and EpochStore::Storage (Settings.h), and SessionHost (HostSession.h).
 *
 * Lessons from Phase 0 that every implementation must keep (see the Phase 0 report):
 * - SX126x / STM32WL: tune with RadioLib setFrequency(hz, true); image calibration on every
 *   20 MHz hop leaves the radio deaf for several ms. Calibrate once for 902-928 MHz at start-up.
 * - SX1276 FSK: never call RadioLib getRSSI() mid-slot (it restarts the receiver and leaves standby);
 *   read the RSSI register while a packet arrives. Re-arm with AutoRestartRxMode, not startReceive().
 * - SX1276: stream the 255-byte frame through the 64-byte FIFO (threshold 31) and service it every 2 ms.
 * - SAMD21: AES-GCM takes 7.5 ms; seal a slot ahead and open in the quiet part of the slot.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace rtklora {

/** Monotonic clock. */
class Clock
{
  public:
    virtual ~Clock() {}
    /** Microseconds since boot, 64-bit (never wraps in practice). */
    virtual uint64_t micros64() = 0;
    /** Milliseconds since boot (may wrap; the core uses wrap-safe differences). */
    virtual uint32_t millis32() = 0;
};

/** Long-frame GFSK radio (255-byte packets, Phase 0 settings). */
class LinkRadio
{
  public:
    virtual ~LinkRadio() {}
    /** Configure GFSK 125 kb/s, +/-50 kHz, BT 0.5, 40-bit preamble, sync 53 46 48 32, at @p power dBm drive. */
    virtual bool begin(int8_t power) = 0;
    /** Change the drive level. */
    virtual bool setPower(int8_t power) = 0;
    /** Retune without recalibrating. */
    virtual bool tune(uint32_t frequencyHz) = 0;
    /** Load a 255-byte packet so launch() can start it within the late-launch limit. */
    virtual bool stage(const uint8_t *packet) = 0;
    /** Start transmitting the staged packet now. */
    virtual bool launch() = 0;
    /** Service transmission: 0 = still sending, 1 = sent, negative = failed. */
    virtual int pollTransmit() = 0;
    /** Start reception on the current channel (full restart). */
    virtual bool startReceive() = 0;
    /** Ready for the next packet on the same channel, as quickly as the radio allows. */
    virtual bool rearmReceive() = 0;
    /**
     * Service reception: 0 = nothing yet, 1 = a full 255-byte packet is in @p packet, negative = error
     * (restart with startReceive()). @p rssiDbm is the level measured during the packet.
     */
    virtual int pollReceive(uint8_t *packet, float &rssiDbm) = 0;
    /** Idle the radio (oscillator kept running). */
    virtual void standby() = 0;
};

} // namespace rtklora
