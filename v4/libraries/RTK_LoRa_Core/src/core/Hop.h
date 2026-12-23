/**
 * @file Hop.h
 * @brief Channel plan and per-network hop sequence (Protocol spec sections 3.1 and 3.2).
 *
 * Derived from Universal FHSS (MIT licence, see LICENSE_UniversalFhss.txt).
 */
#pragma once

#include <stdint.h>

namespace rtklora {

constexpr uint8_t kChannels = 50;               ///< Hopping channels (FCC 15.247(a)(1)(i) minimum).
constexpr uint32_t kFirstChannelHz = 902250000; ///< Channel 0 carrier.
constexpr uint32_t kChannelSpacingHz = 500000;  ///< Channel spacing (>= the 20 dB bandwidth).
/** Channel a Rover listens on while unsynchronised: 920.25 MHz (decided 18 Dec 2026). */
constexpr uint8_t kAcquisitionChannel = 36;

/** Carrier frequency of a channel index (0-49), in Hz. */
constexpr uint32_t channelHz(uint8_t channel)
{
    return kFirstChannelHz + kChannelSpacingHz * channel;
}

/**
 * @brief Pseudo-random permutation of the 50 channels for one network ID.
 *
 * Slot s uses entry (s mod 50), so every channel is used exactly once every 50 slots (5 s).
 * The shuffle is a Fisher-Yates pass driven by xorshift32 seeded from the network ID.
 */
class HopSequence
{
  public:
    /** @param network Network ID, 1-0xFFFF. 0 is accepted but never used on air. */
    explicit HopSequence(uint16_t network = 1);

    /** Rebuild the permutation for another network ID. */
    void setNetwork(uint16_t network);

    /** Network ID this sequence was built for. */
    uint16_t network() const { return _network; }

    /** Channel index used in slot @p slot. */
    uint8_t channel(uint32_t slot) const { return _order[slot % kChannels]; }

    /** Carrier frequency used in slot @p slot, in Hz. */
    uint32_t frequencyHz(uint32_t slot) const { return channelHz(channel(slot)); }

    /** Position (0-49) of @p channel in the permutation; slots with (slot mod 50) == this use it. */
    uint8_t indexOf(uint8_t channel) const;

  private:
    uint16_t _network = 0;
    uint8_t _order[kChannels];
};

} // namespace rtklora
