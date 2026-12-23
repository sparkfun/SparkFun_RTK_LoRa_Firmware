#include "LinkEngine.h"

using namespace rtklora;

namespace {

/** PRBS-9 test cell, seeded from the slot and position (identical to the Phase 0 spike). */
void patternCell(uint32_t slot, uint8_t position, frame::Cell &cell)
{
    uint8_t data[frame::kCellDataBytes];
    uint16_t lfsr = static_cast<uint16_t>(((slot * 2u + position) * 0x9E37u) & 0x1FF);
    if (!lfsr)
        lfsr = 0x1FF;
    for (size_t i = 0; i < sizeof(data); ++i)
    {
        uint8_t b = 0;
        for (int bit = 0; bit < 8; ++bit)
        {
            const uint16_t nb = ((lfsr >> 8) ^ (lfsr >> 4)) & 1;
            lfsr = static_cast<uint16_t>(((lfsr << 1) | nb) & 0x1FF);
            b = static_cast<uint8_t>((b << 1) | nb);
        }
        data[i] = b;
    }
    frame::makeDataCell(data, sizeof(data), frame::kNoMessageStart, cell);
}

uint32_t bitErrors(const frame::Cell &a, const frame::Cell &b)
{
    uint32_t n = 0;
    for (size_t i = 0; i < frame::kCellBytes; ++i)
        n += static_cast<uint32_t>(__builtin_popcount(static_cast<unsigned>(a.bytes[i] ^ b.bytes[i])));
    return n;
}

} // namespace

// ------------------------------------------------------------------------------------------ control

bool LinkEngine::start(const Settings &settings, uint64_t epoch, bool test, bool crypto, uint32_t quietMs,
                       uint64_t nowUs)
{
    stop();
    _stats = LinkStats();
    _lateOwn = 0;
    _role = settings.role;
    _network = settings.effectiveNetwork();
    settings.effectiveKey(_key);
    _test = test;
    _crypto = crypto || !test; // clear-text frames only in bench test mode
    if (_role == Role::Base)
    {
        if (!epoch)
            return false; // no fresh epoch: never risk a nonce reuse
        _epoch = epoch;
        _packer.setMode(settings.payload);
        _scheduler = BaseScheduler();
        _scheduler.start(nowUs, _network, quietMs);
        _haveSlot = false;
        _txBusy = false;
        _staged = -1;
        _nextPosition = 3;
#if RTK_DEFER_CRYPTO
        // Slot 0 is sealed now, during the start-up silence; later slots one slot ahead.
        _preparedSlot = 0xFFFFFFFFu;
        buildSlot(0, 0);
        for (uint8_t p = 0; p < 3; ++p)
            seal(p);
        _preparedSlot = 0;
        _preparedCount = 3;
#endif
        _radio.standby();
    }
    else
    {
        _assembler.setMode(settings.payload);
        _tracker.begin(nowUs, _network);
        _haveRoverSlot = false;
#if RTK_DEFER_CRYPTO
        _queued = _opened = 0;
#endif
        roverListen(_tracker.listenChannel(nowUs));
    }
    _running = true;
    return true;
}

void LinkEngine::stop()
{
    if (!_running)
        return;
    _running = false;
    _scheduler.stop();
    _txBusy = false;
    _radio.standby();
}

void LinkEngine::hostData(const uint8_t *data, size_t length, uint32_t nowMs)
{
    if (_running && _role == Role::Base && !_test)
        _packer.write(data, length, nowMs);
}

bool LinkEngine::quietPart(uint64_t nowUs) const
{
    if (!_running)
        return true;
    uint32_t offset;
    if (_role == Role::Base)
    {
        if (_scheduler.quiet(nowUs))
            return true;
        offset = static_cast<uint32_t>((nowUs - _scheduler.origin()) % kSlotUs);
    }
    else
    {
        if (!_tracker.locked())
            return true;
        offset = _tracker.offsetAt(nowUs);
    }
    return offset > 72000 && offset < 90000;
}

void LinkEngine::activity()
{
    digitalWrite(RTK_STATUS_PIN, HIGH);
    _activityUntilMs = millis() + 50;
}

void LinkEngine::service(uint64_t nowUs, uint32_t nowMs)
{
    if (_activityUntilMs && static_cast<int32_t>(nowMs - _activityUntilMs) >= 0)
    {
        digitalWrite(RTK_STATUS_PIN, LOW);
        _activityUntilMs = 0;
    }
    if (!_running)
        return;
    if (_role == Role::Base)
        baseService(nowUs, nowMs);
    else
        roverService(nowUs);
}

// ------------------------------------------------------------------------------------------ Base

void LinkEngine::buildSlot(uint32_t slot, uint32_t nowMs)
{
    if (_test)
    {
        patternCell(slot, 0, _cells[0]);
        patternCell(slot, 1, _cells[1]);
    }
    else
    {
        _packer.makeCell(_cells[0], nowMs);
        _packer.makeCell(_cells[1], nowMs);
    }
    _cells[2] = frame::makeParityCell(_cells[0], _cells[1]);
    _slot = slot;
    _haveSlot = true;
    for (uint8_t p = 0; p < 3; ++p)
        _sealed[p] = _sealTried[p] = false;
}

void LinkEngine::seal(uint8_t p)
{
    const uint32_t t = micros();
    frame::Header h;
    h.network = _network;
    h.epoch = _epoch;
    h.slot = _slot;
    h.position = static_cast<frame::Position>(p);
    _sealTried[p] = true;
    _sealed[p] = frame::seal(h, _cells[p], _key, aead(), _packets[p]);
    RTK_SIM_COST(RTK_SIM_SEAL_US);
    const uint32_t dt = micros() - t;
    if (dt > _stats.sealMaxUs)
        _stats.sealMaxUs = dt;
}

void LinkEngine::baseService(uint64_t nowUs, uint32_t nowMs)
{
    // Packets the scheduler skipped (late) or refused (budget) count with the ones this engine skipped.
    _stats.late = _lateOwn + _scheduler.counters().late;
    _stats.budgetRefused = _scheduler.counters().budgetRefused;
    if (_txBusy)
    {
#if !RTK_DEFER_CRYPTO
        // Seal the next packet while this one is on air (STM32WL: about 3.3 ms of 17 ms).
        if (_nextPosition < 3 && !_sealTried[_nextPosition])
        {
            seal(_nextPosition);
            return;
        }
#endif
        const int r = _radio.pollTransmit();
        if (r == 0 && nowUs - _txStartUs <= kWindowUs)
            return;
        if (r != 1)
        {
            _radio.standby();
            _stats.overruns++;
        }
        _txBusy = false;
        _staged = -1;
        if (_nextPosition < 3 && _sealed[_nextPosition] && _radio.stage(_packets[_nextPosition]))
            _staged = static_cast<int8_t>(_nextPosition);
        else
            _radio.standby(); // SX1276: the transmitter stays on after PacketSent until the mode changes (22 Dec)
        return;
    }

    const BaseScheduler::Action a = _scheduler.poll(nowUs);
    if (a.type == BaseScheduler::ActionType::Tune)
    {
        if (_stats.slots == 0)
            event("Base transmitting");
        _stats.slots++;
        _radio.standby();
        _radio.tune(a.frequencyHz);
        _nextPosition = 0;
        _staged = -1;
#if RTK_DEFER_CRYPTO
        if (_preparedSlot != a.slot || _preparedCount < 3)
        {
            // Not sealed ahead (should not happen): its packets are skipped and counted late.
            buildSlot(a.slot, nowMs);
            for (uint8_t p = 0; p < 3; ++p)
                _sealTried[p] = true;
        }
#else
        buildSlot(a.slot, nowMs);
        seal(0);
#endif
        if (_sealed[0] && _radio.stage(_packets[0]))
            _staged = 0;
        return;
    }
    if (a.type == BaseScheduler::ActionType::Launch)
    {
        const uint8_t p = a.position;
        _nextPosition = static_cast<uint8_t>(p + 1);
        if (!_haveSlot || _slot != a.slot || !_sealed[p] || _staged != static_cast<int8_t>(p))
        {
            _lateOwn++;
            return;
        }
        if (!_radio.launch())
        {
            _stats.overruns++;
            _staged = -1;
            return;
        }
        _txBusy = true;
        _txStartUs = nowUs;
        _stats.sent++;
        _stats.launchCount[p]++;
        _stats.launchLateSumUs[p] += a.lateUs;
        if (a.lateUs > _stats.launchLateMaxUs[p])
            _stats.launchLateMaxUs[p] = a.lateUs;
        _stats.channelUse[a.channel]++;
        activity();
        return;
    }

    // Nothing due: prepare ahead.
    if (_nextPosition < 3)
    {
#if !RTK_DEFER_CRYPTO
        if (!_sealTried[_nextPosition])
            seal(_nextPosition);
#endif
        if (_staged != static_cast<int8_t>(_nextPosition) && _sealed[_nextPosition] &&
            _radio.stage(_packets[_nextPosition]))
            _staged = static_cast<int8_t>(_nextPosition);
        return;
    }
#if RTK_DEFER_CRYPTO
    // This slot is done: build and seal the next slot's packets, one per pass, in the quiet part.
    if (_haveSlot && !_scheduler.quiet(nowUs))
    {
        const uint32_t target = _scheduler.slotAt(nowUs) + 1;
        if (_preparedSlot != target)
        {
            buildSlot(target, nowMs);
            _preparedSlot = target;
            _preparedCount = 0;
        }
        if (_preparedCount < 3)
            seal(_preparedCount++);
    }
#endif
}

// ------------------------------------------------------------------------------------------ Rover

bool LinkEngine::acceptTimed(const uint8_t *packet, size_t size, const uint8_t *key, Aead &a)
{
    const bool ok = _decoder.accept(packet, size, key, a);
    RTK_SIM_COST(RTK_SIM_OPEN_US);
    return ok;
}

void LinkEngine::roverListen(uint8_t channel, bool receiveNow)
{
    _listenChannel = channel;
    _rxPending = !receiveNow;
    _radio.standby();
    _radio.tune(channelHz(channel)); // SX1276: leaves the synthesiser locked (FSTX)
    if (receiveNow)
        _radio.startReceive();
}

void LinkEngine::noteListen(uint64_t nowUs)
{
    // How far into the slot the receiver is running on the new channel (D0 starts at 10 ms).
    const uint64_t t = nowUs + static_cast<uint32_t>(micros() - static_cast<uint32_t>(nowUs));
    const uint32_t off = _tracker.offsetAt(t);
    _stats.listenCount++;
    _stats.listenSumUs += off;
    if (off < _stats.listenMinUs)
        _stats.listenMinUs = off;
    if (off > _stats.listenMaxUs)
        _stats.listenMaxUs = off;
}

void LinkEngine::roverFinishSlot()
{
#if RTK_DEFER_CRYPTO
    while (_opened < _queued)
    {
        const Queued &q = _queue[_opened++];
        if (acceptTimed(q.packet, frame::kPacketBytes, _key, aead()))
        {
            frame::Header h;
            frame::readHeader(q.packet, frame::kPacketBytes, h);
            if (_tracker.onPacket(h, q.doneUs, _listenChannel) == RoverTracker::Verdict::Confirmed)
                _stats.locks++;
        }
        else
            _stats.authFail++;
    }
    _queued = _opened = 0;
#endif
    if (!_haveRoverSlot || !_decoder.active())
        return;
    const uint8_t received = _decoder.received();
    frame::Cell c0, c1;
    bool recovered = false;
    const uint8_t mask = _decoder.finish(c0, c1, recovered);
    const bool counted = _tracker.locked();
    if (counted)
    {
        _stats.cellsExpected += 2;
        for (uint8_t p = 0; p < 3; ++p)
            if (received & (1u << p))
                _stats.rxByPos[p]++;
        if (recovered)
            _stats.parityRecoveries++;
    }
    for (uint8_t p = 0; p < 2; ++p)
    {
        const bool present = (mask >> p) & 1;
        const frame::Cell &c = p ? c1 : c0;
        if (present && counted)
            _stats.cellsOk++;
        if (_test)
        {
            if (present && counted)
            {
                frame::Cell expected;
                patternCell(_roverSlot, p, expected);
                _stats.bitsCompared += frame::kCellBytes * 8u;
                _stats.bitErrors += bitErrors(c, expected);
            }
        }
        else
            _assembler.push(&c, present);
    }
    if (counted && received != 7 && _test)
    {
        char line[64];
        snprintf(line, sizeof(line), "EVENT SLOT %lu ch=%u pkts=%u%u%u cells=%u%u", static_cast<unsigned long>(_roverSlot),
                 static_cast<unsigned>(_tracker.hops().channel(_roverSlot)), received & 1, (received >> 1) & 1,
                 (received >> 2) & 1, mask & 1, (mask >> 1) & 1);
        event(line);
    }
}

void LinkEngine::roverAccept(const uint8_t *packet, uint64_t doneUs)
{
    frame::Header h;
    if (!frame::readHeader(packet, frame::kPacketBytes, h) || h.network != _network)
    {
        _stats.authFail++;
        return;
    }
    const bool current = _haveRoverSlot && _decoder.active() && h.slot == _roverSlot && h.epoch == _tracker.epoch() &&
                         _tracker.state() != RoverTracker::State::Acquiring;
    if (current)
    {
#if RTK_DEFER_CRYPTO
        if (_queued < 3)
        {
            memcpy(_queue[_queued].packet, packet, frame::kPacketBytes);
            _queue[_queued].doneUs = doneUs;
            _queued++;
        }
        else
            _stats.authFail++;
        return;
#else
        if (!acceptTimed(packet, frame::kPacketBytes, _key, aead()))
        {
            _stats.authFail++;
            return;
        }
        const RoverTracker::Verdict v = _tracker.onPacket(h, doneUs, _listenChannel);
        if (v == RoverTracker::Verdict::Confirmed)
        {
            _stats.locks++;
            char line[40];
            snprintf(line, sizeof(line), "EVENT LOCK slot=%lu", static_cast<unsigned long>(h.slot));
            event(line);
        }
        return;
#endif
    }
    // Acquiring, or a packet that does not belong to the slot being decoded: authenticate it first.
    frame::Header oh;
    frame::Cell oc;
    const bool authentic = frame::open(packet, frame::kPacketBytes, _network, _key, aead(), oh, oc);
    RTK_SIM_COST(RTK_SIM_OPEN_US);
    if (!authentic)
    {
        _stats.authFail++;
        return;
    }
    const RoverTracker::Verdict v = _tracker.onPacket(oh, doneUs, _listenChannel);
    if (v == RoverTracker::Verdict::Candidate)
    {
        if (!_haveRoverSlot || _roverSlot != oh.slot || !_decoder.active())
        {
            _roverSlot = oh.slot;
            _haveRoverSlot = true;
            _decoder.begin(_network, oh.epoch, oh.slot);
        }
        acceptTimed(packet, frame::kPacketBytes, _key, aead());
    }
}

void LinkEngine::roverService(uint64_t nowUs)
{
    const RoverTracker::State before = _tracker.state();
    if (_tracker.tick(nowUs) && _tracker.state() == RoverTracker::State::Acquiring)
    {
        if (before == RoverTracker::State::Locked)
        {
            _stats.losses++;
            event("EVENT LOSS");
        }
        roverFinishSlot();
        _haveRoverSlot = false;
        _assembler.gap();
        roverListen(_tracker.listenChannel(nowUs));
    }
    if (_tracker.state() == RoverTracker::State::Acquiring)
    {
        // Acquisition plan: move to the next channel every kAcqDwellUs.
        const uint8_t ch = _tracker.listenChannel(nowUs);
        if (ch != _listenChannel)
            roverListen(ch);
    }
    if (_tracker.state() != RoverTracker::State::Acquiring)
    {
        const uint32_t slot = _tracker.slotAt(nowUs);
        if (!_haveRoverSlot || slot != _roverSlot)
        {
            const bool skipped = _haveRoverSlot && slot != _roverSlot + 1;
            roverFinishSlot();
            if (skipped)
                _assembler.gap();
            _roverSlot = slot;
            _haveRoverSlot = true;
            _decoder.begin(_network, _tracker.epoch(), slot);
            if (_tracker.locked())
                _stats.slots++;
            const bool defer = _rxStartUs > 0 && _tracker.locked();
            roverListen(_tracker.hops().channel(slot), !defer);
            if (_tracker.locked() && !defer)
                noteListen(nowUs);
        }
#if RTK_DEFER_CRYPTO
        if (_opened < _queued && _tracker.offsetAt(nowUs) >= kDeferredOpenUs)
        {
            const Queued &q = _queue[_opened++];
            if (acceptTimed(q.packet, frame::kPacketBytes, _key, aead()))
            {
                frame::Header h;
                frame::readHeader(q.packet, frame::kPacketBytes, h);
                if (_tracker.onPacket(h, q.doneUs, _listenChannel) == RoverTracker::Verdict::Confirmed)
                {
                    _stats.locks++;
                    event("EVENT LOCK");
                }
            }
            else
                _stats.authFail++;
            return;
        }
#endif
    }

    if (_rxPending)
    {
        // AT+RXSTART: tuned at the hop; start the receiver only shortly before D0.
        if (_tracker.state() == RoverTracker::State::Acquiring || _tracker.offsetAt(nowUs) >= _rxStartUs)
        {
            _radio.startReceive();
            _rxPending = false;
            if (_tracker.locked())
                noteListen(nowUs);
        }
        return;
    }

    float rssi = 0;
    const int r = _radio.pollReceive(_rxBuf, rssi);
    if (r == 0)
        return;
    if (r < 0)
    {
        _stats.rxBad++;
        _radio.startReceive();
        return;
    }
    // Re-arm first: the next packet starts about 3 ms after this one ended.
    _radio.rearmReceive();
    _stats.rx++;
    _stats.lastRssi = rssi;
    if (_tracker.locked())
        _tracker.noteRssi(_listenChannel, rssi, nowUs); // strongest recent channel is tried first after a loss
    activity();
    roverAccept(_rxBuf, nowUs);
}
