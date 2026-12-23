#include "core/Hop.h"

namespace rtklora {

HopSequence::HopSequence(uint16_t network)
{
    setNetwork(network);
}

void HopSequence::setNetwork(uint16_t network)
{
    _network = network;
    for (uint8_t i = 0; i < kChannels; ++i)
        _order[i] = i;
    uint32_t x = 0x9e3779b9u ^ (static_cast<uint32_t>(network) * 0x85ebca6bu);
    if (!x)
        x = 1;
    for (uint8_t i = kChannels - 1; i > 0; --i)
    {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        const uint8_t j = static_cast<uint8_t>(x % (i + 1u));
        const uint8_t t = _order[i];
        _order[i] = _order[j];
        _order[j] = t;
    }
}

uint8_t HopSequence::indexOf(uint8_t channel) const
{
    for (uint8_t i = 0; i < kChannels; ++i)
        if (_order[i] == channel)
            return i;
    return 0xff;
}

} // namespace rtklora
