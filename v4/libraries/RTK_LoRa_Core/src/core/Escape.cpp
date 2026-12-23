#include "core/Escape.h"

namespace rtklora {

constexpr uint32_t EscapeDetector::kGuardMs;

void EscapeDetector::begin(uint32_t nowMs, bool strict)
{
    _strict = strict;
    _lastByteMs = nowMs;
    _plus = _crlf = _held = 0;
    _loosePlus = 0;
}

void EscapeDetector::release(uint8_t out[6], size_t &outLen)
{
    for (uint8_t i = 0; i < _held; ++i)
        out[outLen++] = _heldBytes[i];
    _plus = _crlf = _held = 0;
}

EscapeDetector::Event EscapeDetector::push(uint8_t byte, uint32_t nowMs, uint8_t out[6], size_t &outLen)
{
    outLen = 0;
    const uint32_t silence = nowMs - _lastByteMs;
    _lastByteMs = nowMs;

    if (!_strict)
    {
        _loosePlus = byte == '+' ? static_cast<uint8_t>(_loosePlus + 1) : 0;
        if (_loosePlus >= 3)
        {
            _loosePlus = 0;
            return Event::Escape;
        }
        out[outLen++] = byte;
        return Event::None;
    }

    if (_plus == 0)
    {
        if (byte == '+' && silence >= kGuardMs)
        {
            _plus = 1;
            _heldBytes[_held++] = byte;
            return Event::None;
        }
        out[outLen++] = byte;
        return Event::None;
    }
    if (_plus < 3)
    {
        if (byte == '+')
        {
            _plus++;
            _heldBytes[_held++] = byte;
            return Event::None;
        }
        release(out, outLen);
        out[outLen++] = byte;
        return Event::None;
    }
    // "+++" held: waiting for trailing silence, or CR/LF then "AT".
    if ((byte == '\r' || byte == '\n') && _crlf < 2)
    {
        _crlf++;
        _heldBytes[_held++] = byte;
        return Event::None;
    }
    if (byte == 'A' || byte == 'a')
    {
        _plus = _crlf = _held = 0;
        out[outLen++] = byte;
        return Event::EscapeAndByte;
    }
    release(out, outLen);
    out[outLen++] = byte;
    return Event::None;
}

EscapeDetector::Event EscapeDetector::tick(uint32_t nowMs)
{
    if (_strict && _plus == 3 && nowMs - _lastByteMs >= kGuardMs)
    {
        _plus = _crlf = _held = 0;
        return Event::Escape;
    }
    return Event::None;
}

} // namespace rtklora
