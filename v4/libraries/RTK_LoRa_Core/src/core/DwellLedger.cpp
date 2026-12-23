#include "core/DwellLedger.h"

namespace rtklora {

constexpr size_t DwellLedger::kPerChannel;

void DwellLedger::record(uint8_t channel, uint64_t startUs, uint32_t durationUs)
{
    if (channel >= kChannels)
        return;
    _tx[channel][_head[channel]] = {startUs, durationUs};
    _head[channel] = static_cast<uint8_t>((_head[channel] + 1) % kPerChannel);
    _count[channel]++;
}

uint32_t DwellLedger::occupancy(uint8_t channel, uint64_t from, uint64_t to) const
{
    uint64_t sum = 0;
    const size_t n = _count[channel] < kPerChannel ? _count[channel] : kPerChannel;
    for (size_t i = 0; i < n; ++i)
    {
        const Tx &t = _tx[channel][i];
        const uint64_t a = t.start > from ? t.start : from;
        const uint64_t end = t.start + t.duration;
        const uint64_t b = end < to ? end : to;
        if (b > a)
            sum += b - a;
    }
    return static_cast<uint32_t>(sum);
}

uint32_t DwellLedger::worstOccupancyUs(uint8_t channel, uint32_t windowUs) const
{
    uint32_t worst = 0;
    const size_t n = _count[channel] < kPerChannel ? _count[channel] : kPerChannel;
    for (size_t i = 0; i < n; ++i)
    {
        const Tx &t = _tx[channel][i];
        // The maximum over sliding windows is reached with a window edge on a transmission edge.
        const uint64_t starts[2] = {t.start, t.start + t.duration};
        for (int k = 0; k < 2; ++k)
        {
            uint32_t o = occupancy(channel, starts[k], starts[k] + windowUs);
            if (o > worst)
                worst = o;
            const uint64_t from = starts[k] > windowUs ? starts[k] - windowUs : 0;
            o = occupancy(channel, from, starts[k]);
            if (o > worst)
                worst = o;
        }
    }
    return worst;
}

uint32_t DwellLedger::worstOccupancyUs(uint32_t windowUs) const
{
    uint32_t worst = 0;
    for (uint8_t c = 0; c < kChannels; ++c)
    {
        const uint32_t o = worstOccupancyUs(c, windowUs);
        if (o > worst)
            worst = o;
    }
    return worst;
}

void DwellLedger::clear()
{
    for (uint8_t c = 0; c < kChannels; ++c)
    {
        _head[c] = 0;
        _count[c] = 0;
    }
}

} // namespace rtklora
