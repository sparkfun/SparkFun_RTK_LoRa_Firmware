#include "core/BaseScheduler.h"

namespace rtklora {

void BaseScheduler::start(uint64_t nowUs, uint16_t network, uint32_t quietMs)
{
    _hops.setNetwork(network);
    _budget.reset();
    _t0 = nowUs + static_cast<uint64_t>(quietMs) * 1000u;
    _slot = 0;
    _nextPosition = 0;
    _tuned = false;
    _running = true;
}

BaseScheduler::Action BaseScheduler::poll(uint64_t nowUs)
{
    Action a;
    if (!_running || nowUs < _t0)
        return a;
    const uint32_t slot = slotAt(nowUs);
    if (slot != _slot || !_tuned)
    {
        if (_tuned && slot != _slot)
        {
            // Any position not launched in the old slot was missed.
            _counters.late += kPacketsPerSlot - _nextPosition;
        }
        _slot = slot;
        _nextPosition = 0;
        _tuned = true;
        _counters.slots++;
        a.type = ActionType::Tune;
        a.slot = slot;
        a.channel = _hops.channel(slot);
        a.frequencyHz = channelHz(a.channel);
        return a;
    }
    const uint32_t offset = static_cast<uint32_t>((nowUs - _t0) % kSlotUs);
    while (_nextPosition < kPacketsPerSlot && offset >= kPacketOffsetUs[_nextPosition])
    {
        const uint8_t p = _nextPosition++;
        if (offset - kPacketOffsetUs[p] > kLateLaunchUs)
        {
            _counters.late++;
            continue;
        }
        if (!_budget.reserve(slot, offset, kWindowUs))
        {
            _counters.budgetRefused++;
            continue;
        }
        _counters.launches++;
        a.type = ActionType::Launch;
        a.slot = slot;
        a.position = p;
        a.lateUs = offset - kPacketOffsetUs[p];
        a.channel = _hops.channel(slot);
        a.frequencyHz = channelHz(a.channel);
        return a;
    }
    return a;
}

} // namespace rtklora
