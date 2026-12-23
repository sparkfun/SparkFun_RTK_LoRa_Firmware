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
    if (_len == 0 && !isMessageStart(byte))
        return false;
    _buf[_len++] = byte;
    while (_len > 0)
    {
        if (_buf[0] != kRtcmPreamble)
        {
            // NMEA sentence
            const Nmea st = nmeaState();
            if (st == Nmea::More)
                return false;
            if (st == Nmea::Done)
            {
                _complete = true;
                _nmea++;
                return true;
            }
            dropToNextStart();
            continue;
        }
        if (_len >= 2 && (_buf[1] & 0xFC) != 0)
        {
            dropToNextStart(); // reserved bits must be zero: not a frame start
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
        // message start among the bytes held. Iterative, so corrupt input cannot grow the stack.
        _badCrc++;
        dropToNextStart();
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

static int hexValue(uint8_t c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

Rtcm3Scanner::Nmea Rtcm3Scanner::nmeaState() const
{
    // _buf[0] is '$' or '!'. Valid: printable text with no further '$' / '!', then *hh, CR, LF, where hh is
    // the XOR of the bytes between the start character and '*'. Checked over everything held, so it also
    // works after a resynchronisation left several bytes in the buffer.
    uint8_t sum = 0;
    size_t star = 0;
    for (size_t k = 1; k < _len; ++k)
    {
        const uint8_t c = _buf[k];
        if (star == 0)
        {
            if (c == '*')
            {
                star = k;
                continue;
            }
            if (c < 0x20 || c > 0x7E || c == '$' || c == '!')
                return Nmea::Invalid;
            sum ^= c;
            if (k + 1 >= kNmeaMaxSentence)
                return Nmea::Invalid;
            continue;
        }
        const size_t pos = k - star; // 1, 2: hex digits; 3: CR; 4: LF
        if ((pos == 1 || pos == 2) && hexValue(c) < 0)
            return Nmea::Invalid;
        if (pos == 3 && c != '\r')
            return Nmea::Invalid;
        if (pos == 4)
        {
            if (c != '\n' || k != _len - 1)
                return Nmea::Invalid;
            const int got = hexValue(_buf[star + 1]) * 16 + hexValue(_buf[star + 2]);
            return got == sum ? Nmea::Done : Nmea::Invalid;
        }
    }
    return Nmea::More;
}

void Rtcm3Scanner::dropToNextStart()
{
    size_t k = 1;
    while (k < _len && !isMessageStart(_buf[k]))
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
