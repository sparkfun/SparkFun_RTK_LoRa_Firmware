/**
 * @file ByteFifo.h
 * @brief Fixed-size byte ring buffer with absolute (32-bit, wrapping) read and write counters.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace rtklora {

template <size_t N> class ByteFifo
{
  public:
    size_t size() const { return static_cast<size_t>(_head - _tail); }
    size_t space() const { return N - size(); }
    bool empty() const { return _head == _tail; }
    void clear() { _tail = _head; }

    /** Absolute index of the next byte to be read. */
    uint32_t readIndex() const { return _tail; }
    /** Absolute index of the next byte to be written. */
    uint32_t writeIndex() const { return _head; }

    /** Append up to @p n bytes; returns how many fitted. */
    size_t write(const uint8_t *data, size_t n)
    {
        size_t k = 0;
        while (k < n && size() < N)
            _buf[(_head++) % N] = data[k++];
        return k;
    }

    bool put(uint8_t b)
    {
        if (size() >= N)
            return false;
        _buf[(_head++) % N] = b;
        return true;
    }

    /** Remove up to @p n bytes into @p out (may be null to discard); returns the count. */
    size_t read(uint8_t *out, size_t n)
    {
        size_t k = 0;
        while (k < n && !empty())
        {
            const uint8_t b = _buf[(_tail++) % N];
            if (out)
                out[k] = b;
            ++k;
        }
        return k;
    }

    /** Byte at absolute index @p i (must be between readIndex() and writeIndex()). */
    uint8_t at(uint32_t i) const { return _buf[i % N]; }

  private:
    static_assert(N > 0 && (static_cast<uint64_t>(1) << 32) % N == 0, "N must divide 2^32 (use a power of two)");
    uint8_t _buf[N];
    uint32_t _head = 0;
    uint32_t _tail = 0;
};

} // namespace rtklora
