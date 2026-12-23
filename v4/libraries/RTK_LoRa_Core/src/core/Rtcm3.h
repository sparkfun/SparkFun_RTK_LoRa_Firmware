/**
 * @file Rtcm3.h
 * @brief Streaming RTCM3 frame scanner: 0xD3, 6 reserved bits + 10-bit length, payload, CRC-24Q.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace rtklora {

constexpr uint8_t kRtcmPreamble = 0xD3;
constexpr size_t kRtcmMaxPayload = 1023;
constexpr size_t kRtcmMaxFrame = 3 + kRtcmMaxPayload + 3; ///< 1029 bytes.

/**
 * @brief Finds complete, CRC-valid RTCM3 frames in a byte stream.
 *
 * Feed bytes one at a time. When push() returns true, frame() / frameLength() hold one complete frame.
 * Bytes that are not part of a valid frame are discarded; after a bad CRC the scanner resynchronises on
 * the next 0xD3 after the false start. Never recursive: safe on a small MCU stack.
 */
class Rtcm3Scanner
{
  public:
    /** Discard any partial frame. */
    void reset();

    /** Add one byte. Returns true when a valid frame has just completed. */
    bool push(uint8_t byte);

    const uint8_t *frame() const { return _buf; }
    size_t frameLength() const { return _len; }

    /** True while bytes of a candidate frame are held. */
    bool inFrame() const { return _len > 0 && !_complete; }

    uint32_t badCrc() const { return _badCrc; }

  private:
    bool crcOk() const;
    void dropToNextPreamble();
    uint8_t _buf[kRtcmMaxFrame];
    size_t _len = 0;
    size_t _need = 0;
    bool _complete = false;
    uint32_t _badCrc = 0;
};

/** Message number (first 12 bits of the payload) of a complete frame, or 0. */
uint16_t rtcmMessageNumber(const uint8_t *frame, size_t length);

} // namespace rtklora
