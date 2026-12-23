#include "core/TxBudget.h"
#include "core/Timing.h"

namespace rtklora {

bool TxBudget::reserve(uint32_t slot, uint32_t offsetUs, uint32_t rfUs)
{
    if (!_valid || slot != _slot)
    {
        _slot = slot;
        _usedUs = 0;
        _valid = true;
    }
    if (!rfUs || offsetUs < kTxStartUs || offsetUs + rfUs > kTxEndUs || rfUs > kMaxRfPerSlotUs - _usedUs)
        return false;
    _usedUs += rfUs;
    return true;
}

} // namespace rtklora
