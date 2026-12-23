/**
 * @file LinkEngine.h
 * @brief Runs a Base or a Rover on a LinkRadio using the protocol core.
 *
 * Base: BaseScheduler decides when to retune and launch; the cells of each slot are built at the slot
 * start (two data cells from the CellPacker, then parity), sealed one packet ahead (STM32WL: while the
 * previous packet is on air; SAMD21: the whole next slot in the quiet part), staged, and launched only
 * through the scheduler's TxBudget gate.
 *
 * Rover: RoverTracker decides the channel and the lock state; each slot's packets go to a SlotDecoder,
 * and the delivered cells to the StreamAssembler (or, in test mode, to the PRBS checker).
 *
 * Test mode (AT+TEST=1, bench only): the Base sends a PRBS-9 pattern instead of host data and the Rover
 * checks it, counting cells and (with AT+CRYPTO=0) bit errors, as in Phase 0.
 */
#pragma once

#include "BoardConfig.h"

/** Lines the engine wants printed (test mode only). */
class LinkEvents
{
  public:
    virtual ~LinkEvents() {}
    virtual void event(const char *line) = 0;
};

struct LinkStats
{
    // Base
    uint32_t slots = 0;
    uint32_t sent = 0;
    uint32_t late = 0;
    uint32_t overruns = 0;
    uint32_t budgetRefused = 0;
    uint32_t sealMaxUs = 0;
    uint32_t channelUse[rtklora::kChannels] = {};
    uint32_t launchCount[3] = {};     ///< Launches by position (D0, D1, P).
    uint64_t launchLateSumUs[3] = {}; ///< Sum of how late each launch was against its offset.
    uint32_t launchLateMaxUs[3] = {};
    // Rover
    uint32_t rx = 0;
    uint32_t rxBad = 0; ///< Receptions the radio rejected (CRC or length).
    uint32_t authFail = 0;
    uint32_t cellsOk = 0;
    uint32_t cellsExpected = 0;
    uint32_t rxByPos[3] = {};
    uint32_t parityRecoveries = 0;
    uint32_t bitErrors = 0;
    uint64_t bitsCompared = 0;
    uint32_t locks = 0;
    uint32_t losses = 0;
    float lastRssi = 0;
    // Rover, while locked: when the receiver starts on each slot's channel (offset into the slot; D0 is at 10 ms)
    uint32_t listenCount = 0;
    uint64_t listenSumUs = 0;
    uint32_t listenMinUs = 0xFFFFFFFFu;
    uint32_t listenMaxUs = 0;
};

class LinkEngine
{
  public:
    LinkEngine(rtklora::LinkRadio &radio, rtklora::ByteSink &output) : _radio(radio), _assembler(output) {}

    /**
     * @brief Start with the RAM settings.
     * @param epoch Base only: a fresh epoch from the EpochStore (0 = refuse to transmit).
     * @param test  Bench test mode (PRBS pattern).
     * @param crypto false = NullAead (test mode only, for bit-error counts).
     * @param quietMs Base start-up silence (kBaseQuietMs except in bench test builds).
     */
    bool start(const rtklora::Settings &settings, uint64_t epoch, bool test, bool crypto, uint32_t quietMs,
               uint64_t nowUs);
    void stop();

    /// Bench control (AT+RXSTART): 0 = the Rover's receiver starts right after each hop; otherwise it is tuned
    /// at the hop but only starts receiving this many microseconds into the slot (D0 begins at 10000).
    void setRxStartUs(uint32_t us) { _rxStartUs = us; }
    uint32_t rxStartUs() const { return _rxStartUs; }
    bool running() const { return _running; }
    rtklora::Role role() const { return _role; }

    /** Call every loop pass (at least every 200 us while the link runs). */
    void service(uint64_t nowUs, uint32_t nowMs);

    /** Data-port bytes for a Base (ignored by a Rover and in test mode). */
    void hostData(const uint8_t *data, size_t length, uint32_t nowMs);

    /** True when a console print cannot disturb timing (the quiet part of a slot, or not running). */
    bool quietPart(uint64_t nowUs) const;

    /** Base: still in the start-up silence. */
    bool baseWaiting(uint64_t nowUs) const { return _running && _role == rtklora::Role::Base && _scheduler.quiet(nowUs); }

    bool roverLocked() const { return _tracker.locked(); }
    uint8_t listenChannel() const { return _listenChannel; }

    const LinkStats &stats() const { return _stats; }
    const rtklora::RoverTracker &tracker() const { return _tracker; }
    const rtklora::CellPacker &packer() const { return _packer; }
    const rtklora::StreamAssembler &assembler() const { return _assembler; }
    void setEvents(LinkEvents *events) { _events = events; }

  private:
    rtklora::Aead &aead() { return _crypto ? static_cast<rtklora::Aead &>(_gcm) : static_cast<rtklora::Aead &>(_null); }
    void event(const char *line)
    {
        if (_events && _test)
            _events->event(line);
    }
    // Base
    void baseService(uint64_t nowUs, uint32_t nowMs);
    void buildSlot(uint32_t slot, uint32_t nowMs);
    void seal(uint8_t position);
    // Rover
    void roverService(uint64_t nowUs);
    void roverListen(uint8_t channel, bool receiveNow = true);
    void noteListen(uint64_t nowUs);
    void roverFinishSlot();
    void roverAccept(const uint8_t *packet, uint64_t doneUs);
    bool acceptTimed(const uint8_t *packet, size_t size, const uint8_t *key, rtklora::Aead &a);
    void activity();

    rtklora::LinkRadio &_radio;
    rtklora::GcmAead _gcm;
    rtklora::NullAead _null;
    bool _running = false;
    bool _test = false;
    bool _crypto = true;
    rtklora::Role _role = rtklora::Role::Rover;
    uint16_t _network = 1;
    uint8_t _key[rtklora::kKeyBytes] = {};
    LinkEvents *_events = nullptr;
    LinkStats _stats;
    uint32_t _activityUntilMs = 0;
    uint32_t _lateOwn = 0; ///< packets this engine skipped (not sealed or staged in time)

    // Base state
    rtklora::BaseScheduler _scheduler;
    rtklora::CellPacker _packer;
    uint64_t _epoch = 0;
    uint32_t _slot = 0;            ///< slot whose cells are in _cells
    bool _haveSlot = false;
    rtklora::frame::Cell _cells[3];
    uint8_t _packets[3][rtklora::frame::kPacketBytes];
    bool _sealed[3] = {};
    bool _sealTried[3] = {};
    int8_t _staged = -1;            ///< position staged in the radio, -1 = none
    bool _txBusy = false;
    uint64_t _txStartUs = 0;
    uint8_t _nextPosition = 0;      ///< next position this slot may launch
#if RTK_DEFER_CRYPTO
    uint32_t _preparedSlot = 0xFFFFFFFFu; ///< slot whose packets are sealed ahead
    uint8_t _preparedCount = 0;
#endif

    // Rover state
    rtklora::RoverTracker _tracker;
    rtklora::StreamAssembler _assembler;
    rtklora::frame::SlotDecoder _decoder;
    uint8_t _listenChannel = 0;
    uint32_t _rxStartUs = 0;   ///< AT+RXSTART
    bool _rxPending = false;   ///< tuned for this slot, receiver not started yet
    uint32_t _roverSlot = 0;
    bool _haveRoverSlot = false;
    uint8_t _rxBuf[rtklora::frame::kPacketBytes];
#if RTK_DEFER_CRYPTO
    struct Queued
    {
        uint8_t packet[rtklora::frame::kPacketBytes];
        uint64_t doneUs;
    };
    Queued _queue[3];
    uint8_t _queued = 0;
    uint8_t _opened = 0;
#endif
};
