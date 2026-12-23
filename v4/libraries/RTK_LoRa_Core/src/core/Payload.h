/**
 * @file Payload.h
 * @brief What the link carries (decided 18 Dec 2026: RTCM3 by default, transparent bytes as an option).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace rtklora {

/** Payload mode, set by `AT+PAYLOAD=`. */
enum class PayloadMode : uint8_t
{
    Rtcm3 = 0,      ///< Base sends only complete CRC-valid RTCM3 frames and checksum-valid NMEA sentences (with
                    ///< CR LF); Rover outputs only complete messages.
    Transparent = 1 ///< Bytes in order, unchanged; bytes in a lost cell are lost (no framing).
};

/** Where assembled output goes (the board's data port). */
class ByteSink
{
  public:
    virtual ~ByteSink() {}
    virtual void write(const uint8_t *data, size_t length) = 0;
};

} // namespace rtklora
