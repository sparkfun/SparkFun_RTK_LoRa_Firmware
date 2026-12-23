/**
 * @file Crc.h
 * @brief CRC-32 (settings records) and CRC-24Q (RTCM3 frames).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace rtklora {

/** CRC-32 (IEEE 802.3, reflected, init and final XOR 0xFFFFFFFF). crc32("123456789") = 0xCBF43926. */
uint32_t crc32(const uint8_t *data, size_t length, uint32_t crc = 0);

/** CRC-24Q as used by RTCM3 (polynomial 0x1864CFB, init 0). */
uint32_t crc24q(const uint8_t *data, size_t length, uint32_t crc = 0);

} // namespace rtklora
