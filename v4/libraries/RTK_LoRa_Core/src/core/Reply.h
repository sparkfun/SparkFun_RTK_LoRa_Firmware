/**
 * @file Reply.h
 * @brief Fixed-size text buffer for command replies (no heap).
 */
#pragma once

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

namespace rtklora {

class Reply
{
  public:
    static constexpr size_t kCapacity = 1024; // ATI on a LoRaSerial is about 650 bytes (640 cut its OK, 23 Dec 2026)

    void clear()
    {
        _len = 0;
        _buf[0] = 0;
    }
    /** Append a string (truncated at capacity). */
    void append(const char *text);
    /** Append formatted text (truncated at capacity). */
    void appendf(const char *format, ...)
#if defined(__GNUC__)
        __attribute__((format(printf, 2, 3)))
#endif
        ;
    const char *text() const { return _buf; }
    size_t length() const { return _len; }
    bool truncated() const { return _truncated; }

  private:
    char _buf[kCapacity + 1] = {0};
    size_t _len = 0;
    bool _truncated = false;
};

} // namespace rtklora
