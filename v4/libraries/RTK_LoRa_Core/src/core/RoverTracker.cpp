#include "core/RoverTracker.h"

namespace rtklora {

constexpr uint32_t RoverTracker::kConfirmToleranceUs;
constexpr uint32_t RoverTracker::kConfirmTimeoutUs;
constexpr uint32_t RoverTracker::kAcqDwellUs;
constexpr uint32_t RoverTracker::kAcqMemoryUs;
constexpr uint8_t RoverTracker::kAcqRotationCount;
const uint8_t RoverTracker::kAcqRotation[kAcqRotationCount] = {kAcquisitionChannel, 12, 24, 4, 44, 30};

void RoverTracker::begin(uint64_t nowUs, uint16_t network)
{
    if (network != _hops.network())
    {
        // Channel history belongs to the network it was heard on.
        for (uint8_t c = 0; c < kChannels; ++c)
            _heardS[c] = 0;
    }
    _hops.setNetwork(network);
    _nowUs = nowUs;
    _epoch = 0;
    toAcquiring();
}

void RoverTracker::toAcquiring()
{
    _state = State::Acquiring;
    _acqStartUs = _nowUs;
    buildPlan();
}

void RoverTracker::buildPlan()
{
    // Strongest channel heard within kAcqMemoryUs first, then the fixed rotation.
    const uint32_t nowS = static_cast<uint32_t>(_nowUs / 1000000ULL) + 1;
    int best = -1;
    for (uint8_t c = 0; c < kChannels; ++c)
    {
        if (!_heardS[c] || nowS - _heardS[c] > kAcqMemoryUs / 1000000UL)
            continue;
        if (best < 0 || _quality[c] > _quality[best])
            best = c;
    }
    _planCount = 0;
    if (best >= 0)
        _plan[_planCount++] = static_cast<uint8_t>(best);
    for (uint8_t i = 0; i < kAcqRotationCount; ++i)
        if (kAcqRotation[i] != best)
            _plan[_planCount++] = kAcqRotation[i];
}

void RoverTracker::noteRssi(uint8_t channel, float rssiDbm, uint64_t nowUs)
{
    if (channel >= kChannels)
        return;
    const int16_t q = static_cast<int16_t>(rssiDbm * 4.0f);
    const uint32_t nowS = static_cast<uint32_t>(nowUs / 1000000ULL) + 1;
    const bool fresh = _heardS[channel] && nowS - _heardS[channel] <= kAcqMemoryUs / 1000000UL;
    _quality[channel] = fresh ? static_cast<int16_t>((3 * _quality[channel] + q) / 4) : q;
    _heardS[channel] = nowS;
}

uint8_t RoverTracker::acquisitionPlan(uint8_t *out, uint8_t max) const
{
    uint8_t n = 0;
    for (; n < _planCount && n < max; ++n)
        out[n] = _plan[n];
    return n;
}

int64_t RoverTracker::originFor(const frame::Header &h, uint64_t doneUs) const
{
    const uint8_t p = static_cast<uint8_t>(h.position);
    return static_cast<int64_t>(doneUs) - static_cast<int64_t>(kAirTimeUs) -
           static_cast<int64_t>(kPacketOffsetUs[p]) - static_cast<int64_t>(h.slot) * static_cast<int64_t>(kSlotUs);
}

RoverTracker::Verdict RoverTracker::onPacket(const frame::Header &h, uint64_t doneUs, uint8_t channel)
{
    if (h.network != _hops.network() || _hops.channel(h.slot) != channel)
    {
        _counters.rejected++;
        return Verdict::Rejected;
    }
    const int64_t measured = originFor(h, doneUs);

    if (_state == State::Locked)
    {
        const int64_t err = measured - _origin;
        if (h.epoch != _epoch || h.slot < _lastSlot || h.slot != slotAt(doneUs - kAirTimeUs) ||
            err > static_cast<int64_t>(kConfirmToleranceUs) || err < -static_cast<int64_t>(kConfirmToleranceUs))
        {
            _counters.rejected++;
            return Verdict::Rejected;
        }
        _origin += err / 4;
        _lastSlot = h.slot;
        _lastGoodUs = doneUs;
        return Verdict::Tracked;
    }

    if (_state == State::Provisional && h.epoch == _epoch && h.slot > _candidateSlot)
    {
        const int64_t err = measured - _origin;
        _counters.lastConfirmErrUs = static_cast<int32_t>(err > INT32_MAX ? INT32_MAX : (err < INT32_MIN ? INT32_MIN : err));
        if (err <= static_cast<int64_t>(kConfirmToleranceUs) && err >= -static_cast<int64_t>(kConfirmToleranceUs))
        {
            _origin += err / 4;
            _state = State::Locked;
            _lastSlot = h.slot;
            _lastGoodUs = doneUs;
            _counters.locks++;
            const uint64_t took = doneUs > _acqStartUs ? (doneUs - _acqStartUs) / 1000ULL : 0;
            _counters.lastAcquireMs = static_cast<uint32_t>(took);
            if (_counters.lastAcquireMs > _counters.maxAcquireMs)
                _counters.maxAcquireMs = _counters.lastAcquireMs;
            _counters.lastAcquireChannel = _candidateChannel;
            return Verdict::Confirmed;
        }
    }
    if (_state == State::Provisional && h.epoch == _epoch && h.slot == _candidateSlot)
    {
        // Another packet of the candidate slot: consistent timing keeps the candidate, else ignore.
        const int64_t err = measured - _origin;
        if (err <= static_cast<int64_t>(kConfirmToleranceUs) && err >= -static_cast<int64_t>(kConfirmToleranceUs))
            return Verdict::Candidate;
        _counters.rejected++;
        return Verdict::Rejected;
    }
    // New candidate (from acquiring, or a provisional lock that did not fit).
    if (_state == State::Provisional)
        _counters.falseStarts++;
    _state = State::Provisional;
    _origin = measured;
    _epoch = h.epoch;
    _candidateSlot = h.slot;
    _candidateUs = doneUs;
    _candidateChannel = channel;
    _counters.candidates++;
    return Verdict::Candidate;
}

bool RoverTracker::tick(uint64_t nowUs)
{
    _nowUs = nowUs;
    if (_state == State::Locked && static_cast<int64_t>(nowUs - _lastGoodUs) > static_cast<int64_t>(kLockLossUs))
    {
        _counters.losses++;
        toAcquiring();
        return true;
    }
    if (_state == State::Provisional &&
        static_cast<int64_t>(nowUs - _candidateUs) > static_cast<int64_t>(kConfirmTimeoutUs))
    {
        _counters.falseStarts++;
        _state = State::Acquiring; // carry on with the same plan and timing (not back to its start)
        return true;
    }
    return false;
}

uint32_t RoverTracker::slotAt(uint64_t nowUs) const
{
    const int64_t t = static_cast<int64_t>(nowUs) - _origin;
    return t < 0 ? 0 : static_cast<uint32_t>(t / static_cast<int64_t>(kSlotUs));
}

uint32_t RoverTracker::offsetAt(uint64_t nowUs) const
{
    const int64_t t = static_cast<int64_t>(nowUs) - _origin;
    return t < 0 ? 0 : static_cast<uint32_t>(t % static_cast<int64_t>(kSlotUs));
}

uint8_t RoverTracker::listenChannel(uint64_t nowUs) const
{
    if (_state == State::Acquiring)
    {
        if (!_planCount)
            return kAcquisitionChannel;
        const uint64_t t = nowUs > _acqStartUs ? nowUs - _acqStartUs : 0;
        return _plan[(t / kAcqDwellUs) % _planCount];
    }
    return _hops.channel(slotAt(nowUs));
}

} // namespace rtklora
