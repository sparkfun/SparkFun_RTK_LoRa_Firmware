/**
 * @file PortArbiter.h
 * @brief One input port at a time when two ports feed one host session (LoRaSerial: USB and Serial1).
 *
 * Both ports may carry commands or data (Protocol spec section 8.1). Bytes from the two are never mixed:
 * the port that sent last owns the input until it has been silent for kHoldMs, and bytes from the other
 * port meanwhile are dropped and counted. Mixing two byte streams would corrupt both (an RTCM frame
 * from the GNSS split by a command typed on USB fails its CRC, and the command is lost too).
 */
#pragma once

#include <stdint.h>
#include <stddef.h>

namespace rtklora {

class PortArbiter
{
  public:
    static constexpr uint32_t kHoldMs = 500;
    static constexpr uint8_t kPorts = 2;

    /**
     * @brief Decide whether @p length bytes that arrived on @p port at @p nowMs are used.
     * @return true to pass them to the session; false if the other port owns the input (they are counted).
     */
    bool accept(uint8_t port, size_t length, uint32_t nowMs)
    {
        if (port >= kPorts || length == 0)
            return false;
        if (_owner < 0 || _owner == port || nowMs - _lastMs >= kHoldMs)
        {
            _owner = static_cast<int8_t>(port);
            _lastMs = nowMs;
            return true;
        }
        _dropped[port] += static_cast<uint32_t>(length);
        return false;
    }

    /** Port that owns the input now (-1 = none yet). */
    int owner() const { return _owner; }

    /** Bytes dropped from @p port because the other port owned the input. */
    uint32_t dropped(uint8_t port) const { return port < kPorts ? _dropped[port] : 0; }

  private:
    int8_t _owner = -1;
    uint32_t _lastMs = 0;
    uint32_t _dropped[kPorts] = {0, 0};
};

} // namespace rtklora
