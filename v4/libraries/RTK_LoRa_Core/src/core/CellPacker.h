/**
 * @file CellPacker.h
 * @brief Base side: turns data-port bytes into 224-byte cells (Protocol spec section 7).
 *
 * RTCM3 mode: input runs through a message scanner; only complete, CRC-valid RTCM3 frames and complete,
 * checksum-valid NMEA sentences (with their CR LF) are queued, with their arrival time. Other bytes are
 * dropped. A frame that has not started sending
 * within kMaxAgeMs of arrival is dropped, so latency stays bounded when input outruns the link.
 * Each cell records where the first frame starting inside it begins, so a Rover can resynchronise
 * after a lost cell.
 *
 * Transparent mode: bytes are queued and sent in order with no framing.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "core/ByteFifo.h"
#include "core/LongFrame.h"
#include "core/Payload.h"
#include "core/Rtcm3.h"

namespace rtklora {

class CellPacker
{
  public:
    static constexpr size_t kQueueBytes = 4096; ///< Data queue (about 0.9 s of a full link).
    static constexpr size_t kMaxFrames = 64;    ///< RTCM3 frames queued.
    static constexpr uint32_t kMaxAgeMs = 1000; ///< Drop a frame not started within this time.

    struct Counters
    {
        uint32_t framesQueued = 0;   ///< Messages accepted (RTCM3 frames and NMEA sentences).
        uint32_t framesAged = 0;     ///< Frames dropped by the 1 s age limit.
        uint32_t framesOverflow = 0; ///< Frames (or transparent bytes) dropped for lack of space.
        uint32_t bytesIgnored = 0;   ///< Bytes dropped in RTCM3 mode that formed no RTCM3 frame or NMEA sentence.
        uint32_t bytesSent = 0;      ///< Payload bytes placed in cells.
    };

    explicit CellPacker(PayloadMode mode = PayloadMode::Rtcm3) : _mode(mode) {}

    /** Change mode; clears the queue. */
    void setMode(PayloadMode mode);
    PayloadMode mode() const { return _mode; }

    /** Feed data-port bytes received at @p nowMs. */
    void write(const uint8_t *data, size_t length, uint32_t nowMs);

    /** Fill the next data cell (possibly empty) at @p nowMs. */
    void makeCell(frame::Cell &cell, uint32_t nowMs);

    /** Bytes waiting to be sent. */
    size_t pending() const { return _queue.size(); }

    const Counters &counters() const { return _counters; }

    /** Empty the queue and the scanner. */
    void clear();

  private:
    struct FrameMark
    {
        uint32_t start;   ///< Absolute queue index of the frame's first byte.
        uint16_t length;  ///< Frame length.
        uint32_t arrival; ///< Arrival time, ms.
    };
    void dropAged(uint32_t nowMs);
    void retireSent();

    PayloadMode _mode;
    ByteFifo<kQueueBytes> _queue;
    Rtcm3Scanner _scanner;
    size_t _sinceMessage = 0;  ///< Bytes fed since the last complete message.
    uint32_t _ignoredDone = 0; ///< Bytes known to have formed no message.
    FrameMark _marks[kMaxFrames];
    uint8_t _markHead = 0;  ///< Next free mark slot (count = _markCount).
    uint8_t _markCount = 0; ///< Marks held, oldest at (_markHead - _markCount).
    Counters _counters;
};

/**
 * @brief Rover side: turns received cells back into the data stream.
 *
 * Cells must be offered in sequence (data 0 then data 1 of each slot), with present = false for
 * each cell that was lost (and for every cell of a missed slot). RTCM3 mode writes only complete,
 * CRC-valid RTCM3 frames and checksum-valid NMEA sentences to the sink; after a lost cell it skips to the next frame start the Base marked.
 */
class StreamAssembler
{
  public:
    struct Counters
    {
        uint32_t framesOut = 0;  ///< Complete frames written.
        uint32_t bytesOut = 0;   ///< Bytes written.
        uint32_t gaps = 0;       ///< Lost cells seen.
    };

    StreamAssembler(ByteSink &sink, PayloadMode mode = PayloadMode::Rtcm3) : _sink(sink), _mode(mode) {}

    void setMode(PayloadMode mode);
    PayloadMode mode() const { return _mode; }

    /** Offer the next cell in sequence; @p cell is ignored when @p present is false. */
    void push(const frame::Cell *cell, bool present);

    /** Mark a loss of unknown length (lock lost): resynchronise at the next marked frame start. */
    void gap();

    const Counters &counters() const { return _counters; }

  private:
    ByteSink &_sink;
    PayloadMode _mode;
    Rtcm3Scanner _scanner;
    bool _synced = false;
    Counters _counters;
};

} // namespace rtklora
