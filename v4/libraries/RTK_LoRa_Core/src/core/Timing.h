/**
 * @file Timing.h
 * @brief Slot timing of the Universal FHSS long-frame profile (Protocol spec section 3.3).
 *
 * Every 100 ms slot uses one channel. A Base sends three 255-byte GFSK packets in fixed positions:
 * data cell 0 at 10 ms, data cell 1 at 30 ms and the parity cell at 50 ms after the slot start.
 * The last 20 ms of the slot (80-100 ms) are always quiet so the radios can retune.
 */
#pragma once

#include <stdint.h>

namespace rtklora {

constexpr uint32_t kSlotUs = 100000;          ///< Slot length.
constexpr uint32_t kBitRate = 125000;         ///< GFSK bit rate, bit/s.
constexpr uint32_t kDeviationHz = 50000;      ///< GFSK peak deviation.
constexpr uint8_t kPacketsPerSlot = 3;        ///< Data 0, Data 1, Parity.
/** Launch offset of each packet position within the slot. */
constexpr uint32_t kPacketOffsetUs[kPacketsPerSlot] = {10000, 30000, 50000};
/** Air time of one frame: (5 preamble + 4 sync + 1 length + 255 payload) bytes x 8 / 125 kb/s. */
constexpr uint32_t kAirTimeUs = 16960;
/** Window reserved per packet in the transmit budget (air time plus PA ramp and margin). */
constexpr uint32_t kWindowUs = 18000;
/** Earliest offset in a slot at which any transmission may start. */
constexpr uint32_t kTxStartUs = 10000;
/** Latest offset in a slot by which every transmission must have ended. */
constexpr uint32_t kTxEndUs = 80000;
/** Most RF time one slot may use: the hard per-visit dwell cap. */
constexpr uint32_t kMaxRfPerSlotUs = 70000;
/** A packet that cannot launch within this time of its offset is skipped, never shifted. */
constexpr uint32_t kLateLaunchUs = 1000;
/** RF silence a Base keeps after start-up before its first slot (dwell bound across restarts). */
constexpr uint32_t kBaseQuietMs = 20000;
/** A locked Rover that hears no authentic packet for this long returns to acquisition. */
constexpr uint32_t kLockLossUs = 600000;
/** Earliest offset at which a deferred-crypto Rover opens queued packets (after the parity packet). */
constexpr uint32_t kDeferredOpenUs = 70000;

} // namespace rtklora
