/**
 * @file DwellLedger.h
 * @brief Records transmissions per channel and reports the worst occupancy in a rolling window.
 *
 * Used by the host tests to prove the dwell bound, and available to firmware for AT+STAT?.
 * Occupancy is the sum of on-air time of a channel's transmissions that falls inside the window
 * (partial overlap counted), as a spectrum analyser in zero span would see it.
 *
 * About 13 KB of RAM: meant for host tests and diagnostics builds, not for the SAMD21 image.
 * In firmware the dwell limit is enforced by TxBudget.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "core/Hop.h"

namespace rtklora {

class DwellLedger
{
  public:
    /** Transmissions remembered per channel: a 20 s window holds at most 5 visits x 3 packets. */
    static constexpr size_t kPerChannel = 16;

    /** Record a transmission on @p channel from @p startUs lasting @p durationUs. */
    void record(uint8_t channel, uint64_t startUs, uint32_t durationUs);

    /**
     * @brief Worst occupancy of @p channel over any window of @p windowUs that ends at or before the
     *        latest recorded transmission. Checks every window that starts or ends on an edge.
     */
    uint32_t worstOccupancyUs(uint8_t channel, uint32_t windowUs) const;

    /** Worst occupancy of any channel. */
    uint32_t worstOccupancyUs(uint32_t windowUs) const;

    /** Total transmissions recorded on @p channel. */
    uint32_t count(uint8_t channel) const { return _count[channel]; }

    /** Forget every recorded transmission. */
    void clear();

  private:
    struct Tx
    {
        uint64_t start;
        uint32_t duration;
    };
    uint32_t occupancy(uint8_t channel, uint64_t from, uint64_t to) const;
    Tx _tx[kChannels][kPerChannel] = {};
    uint8_t _head[kChannels] = {};
    uint32_t _count[kChannels] = {};
};

} // namespace rtklora
