/**
 * @file RoverTracker.h
 * @brief Rover acquisition, slot tracking and lock loss (Protocol spec section 6), radio-independent.
 *
 * Acquiring: listen on one channel at a time, for kAcqDwellUs each (just over one 5 s hop cycle, so every
 * channel's visit falls inside its window). The plan starts with the strongest channel heard while recently
 * locked (re-acquisition after a fade), then rotates through kAcqRotation (36 = 920.25 MHz first, as before,
 * then channels spread over the band). A cold start with no history therefore starts on 36 exactly as before,
 * and the lock time at good signal is unchanged (2.5 s mean, 5 s max); near sensitivity the Rover is no longer
 * stuck on one weak channel (23 Dec 2026). A packet is a lock candidate only if the hop sequence really puts
 * its slot on the channel listened to: a corrupted header with a random slot number fails this check 49 times
 * in 50 (the Phase 0 "false lock" finding).
 *
 * Provisional: follow the candidate's schedule. Locked once a packet from a later slot agrees with the
 * candidate's timing within kConfirmToleranceUs; otherwise back to acquiring after kConfirmTimeoutUs.
 *
 * Locked: accept only packets for the expected slot (and its channel); each refines the slot origin by a
 * quarter of its error. No accepted packet for kLockLossUs: back to acquiring.
 */
#pragma once

#include <stdint.h>
#include "core/Hop.h"
#include "core/LongFrame.h"
#include "core/Timing.h"

namespace rtklora {

class RoverTracker
{
  public:
    static constexpr uint32_t kConfirmToleranceUs = 2000;
    static constexpr uint32_t kConfirmTimeoutUs = 400000;
    static constexpr uint32_t kAcqDwellUs = 5100000;      ///< Time on each acquisition channel.
    static constexpr uint32_t kAcqMemoryUs = 120000000;   ///< A channel heard within this long counts as known.
    static constexpr uint8_t kAcqRotationCount = 6;
    static const uint8_t kAcqRotation[kAcqRotationCount]; ///< 36, then spread over the band.

    enum class State : uint8_t
    {
        Acquiring,
        Provisional,
        Locked
    };

    enum class Verdict : uint8_t
    {
        Rejected,  ///< Not consistent with the schedule: ignore it.
        Candidate, ///< Started (or restarted) a provisional lock.
        Confirmed, ///< Lock confirmed by this packet.
        Tracked    ///< Accepted while locked.
    };

    struct Counters
    {
        uint32_t locks = 0;
        uint32_t losses = 0;
        uint32_t candidates = 0;
        uint32_t rejected = 0;    ///< Authentic packets rejected by the schedule checks.
        uint32_t falseStarts = 0; ///< Provisional locks that were never confirmed.
        uint32_t lastAcquireMs = 0;     ///< Time from starting to acquire to the last lock.
        uint32_t maxAcquireMs = 0;
        uint8_t lastAcquireChannel = 0; ///< Channel the last lock was acquired on.
        int32_t lastConfirmErrUs = 0;   ///< Timing error of the last confirmation attempt (Base clock vs ours).
    };

    /** Start acquiring at @p nowUs for @p network. */
    void begin(uint64_t nowUs, uint16_t network);

    State state() const { return _state; }
    bool locked() const { return _state == State::Locked; }

    /**
     * @brief Offer an authenticated packet's header and its end-of-reception time.
     * @param channel The channel the radio was listening on when it arrived.
     */
    Verdict onPacket(const frame::Header &header, uint64_t doneUs, uint8_t channel);

    /** Advance timers (lock loss, provisional timeout). Returns true if the state changed. */
    bool tick(uint64_t nowUs);

    /**
     * @brief Record the signal strength of a packet received on @p channel while locked; the strongest
     * recent channel is tried first when the lock is lost.
     */
    void noteRssi(uint8_t channel, float rssiDbm, uint64_t nowUs);

    /** The acquisition plan in force (first entry tried first). */
    uint8_t acquisitionPlan(uint8_t *out, uint8_t max) const;

    /** Channel to listen on at @p nowUs. */
    uint8_t listenChannel(uint64_t nowUs) const;

    /** Slot in progress at @p nowUs (when not acquiring). */
    uint32_t slotAt(uint64_t nowUs) const;

    /** Offset within the current slot at @p nowUs (when not acquiring). */
    uint32_t offsetAt(uint64_t nowUs) const;

    /** Epoch of the Base being tracked. */
    uint64_t epoch() const { return _epoch; }

    const Counters &counters() const { return _counters; }
    const HopSequence &hops() const { return _hops; }

  private:
    int64_t originFor(const frame::Header &h, uint64_t doneUs) const;
    void toAcquiring();
    void buildPlan();

    HopSequence _hops;
    State _state = State::Acquiring;
    int64_t _origin = 0;       ///< Time slot 0 started (Base clock mapped to ours).
    uint64_t _epoch = 0;
    uint32_t _lastSlot = 0;
    uint32_t _candidateSlot = 0;
    uint64_t _lastGoodUs = 0;
    uint64_t _candidateUs = 0;
    uint64_t _nowUs = 0;
    uint64_t _acqStartUs = 0;
    uint8_t _candidateChannel = 0;
    uint8_t _plan[kAcqRotationCount + 1] = {};
    uint8_t _planCount = 0;
    int16_t _quality[kChannels] = {};  ///< Smoothed RSSI, dBm x 4.
    uint32_t _heardS[kChannels] = {};  ///< When last heard (seconds of our clock + 1; 0 = never).
    Counters _counters;
};

} // namespace rtklora
