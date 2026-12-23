/**
 * @file Rtcm3.h
 * @brief Streaming message scanner: RTCM3 frames (0xD3, 6 reserved bits + 10-bit length, payload, CRC-24Q)
 * and NMEA 0183 sentences ($ or !, printable text, *hh checksum, CR LF).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace rtklora {

constexpr uint8_t kRtcmPreamble = 0xD3;
constexpr size_t kRtcmMaxPayload = 1023;
constexpr size_t kRtcmMaxFrame = 3 + kRtcmMaxPayload + 3; ///< 1029 bytes.
constexpr size_t kNmeaMaxSentence = 256; ///< Longest NMEA sentence accepted, $ to LF (NMEA 0183 allows 82;
                                         ///< receivers' proprietary sentences can be longer).

/**
 * @brief Finds complete messages in a byte stream: CRC-valid RTCM3 frames and checksum-valid NMEA sentences.
 *
 * Feed bytes one at a time. When push() returns true, frame() / frameLength() hold one complete message: an
 * RTCM3 frame, or an NMEA sentence from its $ (or !) up to and including its CR LF (isNmea() tells which).
 * Bytes that are not part of a valid message are discarded; after a bad CRC or checksum the scanner
 * resynchronises on the next 0xD3, $ or ! after the false start. Never recursive: safe on a small MCU stack.
 * (NMEA added 23 Dec 2026, so RTK Everywhere's radio test, which sends $GNTXT sentences, works with v4.)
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

    /** Bytes of a candidate message held (0 once a message is complete). */
    size_t heldLength() const { return _complete ? 0 : _len; }

    /** True while bytes of a candidate frame are held. */
    bool inFrame() const { return _len > 0 && !_complete; }

    uint32_t badCrc() const { return _badCrc; }

    /** True if the completed message is an NMEA sentence. */
    bool isNmea() const { return _complete && _len && _buf[0] != kRtcmPreamble; }

    uint32_t nmeaSentences() const { return _nmea; }

  private:
    enum class Nmea : uint8_t { More, Done, Invalid };
    bool crcOk() const;
    Nmea nmeaState() const;
    void dropToNextStart();
    uint8_t _buf[kRtcmMaxFrame];
    size_t _len = 0;
    size_t _need = 0;
    bool _complete = false;
    uint32_t _badCrc = 0;
    uint32_t _nmea = 0;
};

/** True for a byte that can start a message: 0xD3 (RTCM3), '$' or '!' (NMEA). */
inline bool isMessageStart(uint8_t b)
{
    return b == kRtcmPreamble || b == '$' || b == '!';
}

/** Message number (first 12 bits of the payload) of a complete frame, or 0. */
uint16_t rtcmMessageNumber(const uint8_t *frame, size_t length);

} // namespace rtklora
