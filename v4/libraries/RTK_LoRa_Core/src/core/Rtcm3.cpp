#include "core/Rtcm3.h"

#include <string.h>
#include "core/Crc.h"

namespace rtklora {

void Rtcm3Scanner::reset()
{
    _len = 0;
    _need = 0;
    _complete = false;
}

bool Rtcm3Scanner::push(uint8_t byte)
{
    if (_complete)
        reset();
    if (_len == 0 && byte != kRtcmPreamble)
        return false;
    _buf[_len++] = byte;
    while (_len > 0)
    {
        if (_len >= 2 && (_buf[1] & 0xFC) != 0)
        {
            dropToNextPreamble(); // reserved bits must be zero: not a frame start
            continue;
        }
        if (_len < 3)
            return false;
        _need = 3 + ((static_cast<size_t>(_buf[1] & 0x03) << 8) | _buf[2]) + 3;
        if (_len < _need)
            return false;
        if (_len == _need && crcOk())
        {
            _complete = true;
            return true;
        }
        // Bad CRC (or a false start whose frame would already have ended): resynchronise on the next
        // 0xD3 among the bytes held. Iterative, so corrupt input cannot grow the stack.
        _badCrc++;
        dropToNextPreamble();
    }
    return false;
}

bool Rtcm3Scanner::crcOk() const
{
    const size_t body = _len - 3;
    const uint32_t got = (static_cast<uint32_t>(_buf[body]) << 16) | (static_cast<uint32_t>(_buf[body + 1]) << 8) |
                         _buf[body + 2];
    return crc24q(_buf, body) == got;
}

void Rtcm3Scanner::dropToNextPreamble()
{
    size_t k = 1;
    while (k < _len && _buf[k] != kRtcmPreamble)
        ++k;
    memmove(_buf, _buf + k, _len - k);
    _len -= k;
    _need = 0;
}

uint16_t rtcmMessageNumber(const uint8_t *frame, size_t length)
{
    if (length < 6 + 2)
        return 0;
    return static_cast<uint16_t>((frame[3] << 4) | (frame[4] >> 4));
}

} // namespace rtklora
