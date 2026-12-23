#include "core/Reply.h"

#include <stdio.h>
#include <string.h>

namespace rtklora {

constexpr size_t Reply::kCapacity;

void Reply::append(const char *text)
{
    const size_t n = strlen(text);
    const size_t room = kCapacity - _len;
    const size_t k = n < room ? n : room;
    memcpy(_buf + _len, text, k);
    _len += k;
    _buf[_len] = 0;
    if (k < n)
        _truncated = true;
}

void Reply::appendf(const char *format, ...)
{
    va_list ap;
    va_start(ap, format);
    const size_t room = kCapacity - _len;
    const int n = vsnprintf(_buf + _len, room + 1, format, ap);
    va_end(ap);
    if (n < 0)
        return;
    if (static_cast<size_t>(n) > room)
    {
        _len = kCapacity;
        _truncated = true;
    }
    else
        _len += static_cast<size_t>(n);
    _buf[_len] = 0;
}

} // namespace rtklora
