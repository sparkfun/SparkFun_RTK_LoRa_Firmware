/**
 * @file Keys.h
 * @brief Network ID and traffic-key helpers (Protocol spec sections 5 and 8.3).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "core/Aead.h"

namespace rtklora {

/**
 * @brief Network ID derived from the `AT+FRQ` frequency when `AT+NET` has not been set:
 *        N = (frequency in kHz mod 65521) + 1, so 1-65521 and never 0.
 */
uint16_t networkFromFrequencyKHz(uint32_t kHz);

/**
 * @brief Public default traffic key for a network ID (decided 18 Dec 2026).
 *
 * Used when no key has been set, so a Torch Base and a Facet FP Rover work with today's RTK
 * Everywhere. Anyone who knows the network ID can compute it: it gives no secrecy. The key is
 * AES-128 of the block "RTKLoRa4" | network (LE) | "DEFKEY" under a fixed published key.
 */
void defaultKey(uint16_t network, uint8_t key[kKeyBytes]);

/** Parse exactly 2 x @p bytes hex digits (either case). Returns false on any other input. */
bool parseHex(const char *text, uint8_t *out, size_t bytes);

/** Write @p bytes as upper-case hex plus a terminating NUL (2 x bytes + 1 characters). */
void formatHex(const uint8_t *in, size_t bytes, char *out);

} // namespace rtklora
