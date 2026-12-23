/**
 * @file Version.h
 * @brief Firmware and protocol version numbers for RTK LoRa v4.
 *
 * RTK Everywhere reads the reply to `AT+V?` ("version:x.y.z") and compares it numerically, so
 * kVersionString must stay a plain x.y.z. Pre-release builds are marked by kBuildTag instead.
 */
#pragma once

#include <stdint.h>

namespace rtklora {

/** Firmware version reported by `AT+V?`. Must be digits and dots only. */
constexpr const char *kVersionString = "4.0.0";
/** Free-form build tag shown by `ATI` (not parsed by RTK Everywhere). */
constexpr const char *kBuildTag = "phase1-core";
/** Over-the-air protocol version, carried in the top bits of the first frame byte. */
constexpr uint8_t kProtocolVersion = 2;

} // namespace rtklora
