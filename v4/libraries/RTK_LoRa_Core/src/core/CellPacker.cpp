#include "core/CellPacker.h"

#include <string.h>

namespace rtklora {

constexpr size_t CellPacker::kQueueBytes;
constexpr size_t CellPacker::kMaxFrames;
constexpr uint32_t CellPacker::kMaxAgeMs;

void CellPacker::setMode(PayloadMode mode)
{
    _mode = mode;
    clear();
}

void CellPacker::clear()
{
    _queue.clear();
    _scanner.reset();
    _markCount = 0;
    _ignoredDone += static_cast<uint32_t>(_sinceMessage);
    _sinceMessage = 0;
}

void CellPacker::write(const uint8_t *data, size_t length, uint32_t nowMs)
{
    if (_mode == PayloadMode::Transparent)
    {
        const size_t n = _queue.write(data, length);
        _counters.framesOverflow += static_cast<uint32_t>(length - n);
        return;
    }
    for (size_t i = 0; i < length; ++i)
    {
        _sinceMessage++;
        if (!_scanner.push(data[i]))
            continue;
        const size_t len = _scanner.frameLength();
        _ignoredDone += static_cast<uint32_t>(_sinceMessage - len); // bytes before it that formed no message
        _sinceMessage = 0;
        if (len > _queue.space() || _markCount >= kMaxFrames)
        {
            _counters.framesOverflow++;
            continue;
        }
        FrameMark &m = _marks[_markHead];
        m.start = _queue.writeIndex();
        m.length = static_cast<uint16_t>(len);
        m.arrival = nowMs;
        _markHead = static_cast<uint8_t>((_markHead + 1) % kMaxFrames);
        _markCount++;
        _queue.write(_scanner.frame(), len);
        _counters.framesQueued++;
    }
    // Ignored so far: everything that formed no message, less what the scanner still holds as a candidate
    _counters.bytesIgnored = _ignoredDone + static_cast<uint32_t>(_sinceMessage - _scanner.heldLength());
}

void CellPacker::retireSent()
{
    while (_markCount)
    {
        const FrameMark &m = _marks[(_markHead + kMaxFrames - _markCount) % kMaxFrames];
        if (static_cast<int32_t>(m.start + m.length - _queue.readIndex()) > 0)
            break;
        _markCount--;
    }
}

void CellPacker::dropAged(uint32_t nowMs)
{
    retireSent();
    while (_markCount)
    {
        const FrameMark &m = _marks[(_markHead + kMaxFrames - _markCount) % kMaxFrames];
        // Only a frame whose first byte is next in the queue (nothing sent yet) may be dropped.
        if (m.start != _queue.readIndex() || static_cast<uint32_t>(nowMs - m.arrival) <= kMaxAgeMs)
            break;
        _queue.read(nullptr, m.length);
        _markCount--;
        _counters.framesAged++;
    }
}

void CellPacker::makeCell(frame::Cell &cell, uint32_t nowMs)
{
    uint8_t buf[frame::kCellDataBytes];
    uint8_t start = frame::kNoMessageStart;
    size_t n = 0;
    if (_mode == PayloadMode::Transparent)
    {
        n = _queue.read(buf, frame::kCellDataBytes);
    }
    else
    {
        // Fill frame by frame, so the age limit is applied at the moment each frame would start.
        while (n < frame::kCellDataBytes)
        {
            dropAged(nowMs);
            if (!_markCount)
                break;
            const FrameMark &m = _marks[(_markHead + kMaxFrames - _markCount) % kMaxFrames];
            if (m.start == _queue.readIndex() && start == frame::kNoMessageStart)
                start = static_cast<uint8_t>(n);
            const size_t left = static_cast<size_t>(m.start + m.length - _queue.readIndex());
            const size_t room = frame::kCellDataBytes - n;
            n += _queue.read(buf + n, left < room ? left : room);
            retireSent();
        }
    }
    _counters.bytesSent += static_cast<uint32_t>(n);
    frame::makeDataCell(buf, n, start, cell);
}

void StreamAssembler::setMode(PayloadMode mode)
{
    _mode = mode;
    gap();
}

void StreamAssembler::gap()
{
    _scanner.reset();
    _synced = false;
}

void StreamAssembler::push(const frame::Cell *cell, bool present)
{
    if (!present || !cell)
    {
        _counters.gaps++;
        gap();
        return;
    }
    const uint8_t count = cell->count();
    const uint8_t *data = cell->data();
    if (_mode == PayloadMode::Transparent)
    {
        if (count)
        {
            _sink.write(data, count);
            _counters.bytesOut += count;
        }
        return;
    }
    size_t i = 0;
    if (!_synced)
    {
        if (cell->firstMessageStart() == frame::kNoMessageStart)
            return; // still inside a frame we lost the start of
        i = cell->firstMessageStart();
        _synced = true;
        _scanner.reset();
    }
    for (; i < count; ++i)
    {
        if (_scanner.push(data[i]))
        {
            _sink.write(_scanner.frame(), _scanner.frameLength());
            _counters.framesOut++;
            _counters.bytesOut += static_cast<uint32_t>(_scanner.frameLength());
        }
    }
}

} // namespace rtklora
