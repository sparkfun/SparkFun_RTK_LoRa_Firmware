/**
 * @file BaseScheduler.h
 * @brief When a Base retunes, seals and launches (Protocol spec section 3.3), independent of the radio.
 *
 * The board calls poll() often with the current time. Each slot it gets one Tune action at the slot
 * start, then a Launch action for each of the three packets when its offset arrives. A packet whose
 * launch would be more than kLateLaunchUs late is skipped (counted), never shifted, and every launch
 * must pass the TxBudget gate, so dwell stays bounded even if the board stalls.
 */
#pragma once

#include <stdint.h>
#include "core/Hop.h"
#include "core/Timing.h"
#include "core/TxBudget.h"

namespace rtklora {

class BaseScheduler
{
  public:
    enum class ActionType : uint8_t
    {
        None,
        Tune,   ///< Retune to channel for slot (slot start; seal packets now if not sealed ahead).
        Launch, ///< Start transmitting packet position of slot now.
    };

    struct Action
    {
        ActionType type = ActionType::None;
        uint32_t slot = 0;
        uint8_t position = 0; ///< 0 = data 0, 1 = data 1, 2 = parity (Launch only).
        uint8_t channel = 0;
        uint32_t frequencyHz = 0;
        uint32_t lateUs = 0;  ///< Launch only: how far past its offset the packet was launched.
    };

    struct Counters
    {
        uint32_t slots = 0;
        uint32_t launches = 0;
        uint32_t late = 0;           ///< Packets skipped for a late launch.
        uint32_t budgetRefused = 0;  ///< Launches refused by TxBudget (should stay 0).
    };

    /**
     * @brief Start (or restart) a Base at @p nowUs. Slot 0 begins kBaseQuietMs later, so that a restart
     *        can never place two visits to one channel closer than the dwell analysis assumes.
     *        @p quietMs may be shortened only by bench test builds.
     */
    void start(uint64_t nowUs, uint16_t network, uint32_t quietMs = kBaseQuietMs);

    /** Stop: poll() returns nothing until start(). */
    void stop() { _running = false; }

    bool running() const { return _running; }

    /** True while in the start-up silence. */
    bool quiet(uint64_t nowUs) const { return _running && nowUs < _t0; }

    /** Next action due at @p nowUs (at most one per call; call again until None). */
    Action poll(uint64_t nowUs);

    /** Slot in progress at @p nowUs (valid after the quiet period). */
    uint32_t slotAt(uint64_t nowUs) const { return static_cast<uint32_t>((nowUs - _t0) / kSlotUs); }

    /** Time slot 0 starts. */
    uint64_t origin() const { return _t0; }

    const HopSequence &hops() const { return _hops; }
    const Counters &counters() const { return _counters; }

  private:
    HopSequence _hops;
    TxBudget _budget;
    uint64_t _t0 = 0;
    uint32_t _slot = 0;
    uint8_t _nextPosition = 0;
    bool _tuned = false;
    bool _running = false;
    Counters _counters;
};

} // namespace rtklora
