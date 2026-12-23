/**
 * @file TxBudget.h
 * @brief Hard per-slot transmit gate (Protocol spec section 3.4).
 *
 * Every launch must be reserved here first. A reservation is refused if it would start before
 * kTxStartUs, end after kTxEndUs, or take the slot's total RF time above kMaxRfPerSlotUs.
 * Because each channel is visited once per 5 s, this caps occupancy at 70 ms per visit:
 * 280 ms in any 20 s and 140 ms in any 10 s, below the 400 ms of 47 CFR 15.247(a)(1)(i),
 * whatever the traffic.
 */
#pragma once

#include <stdint.h>

namespace rtklora {

class TxBudget
{
  public:
    /**
     * @brief Reserve RF time in a slot.
     * @param slot     Slot number of the launch.
     * @param offsetUs Launch offset within the slot.
     * @param rfUs     RF time to reserve (air time plus ramp).
     * @return true if the launch may go ahead.
     */
    bool reserve(uint32_t slot, uint32_t offsetUs, uint32_t rfUs);

    /** Forget all reservations (after a restart). */
    void reset()
    {
        _valid = false;
        _usedUs = 0;
    }

    /** RF time reserved so far in the current slot. */
    uint32_t usedUs() const { return _usedUs; }

  private:
    uint32_t _slot = 0;
    uint32_t _usedUs = 0;
    bool _valid = false;
};

} // namespace rtklora
