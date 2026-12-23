/**
 * @file LongFrame.h
 * @brief 255-byte long-frame codec: header, AES-128-GCM sealed cell, parity (Protocol spec section 4).
 *
 * Derived from Universal FHSS LongFrame (MIT licence, see LICENSE_UniversalFhss.txt).
 *
 * Wire layout (little-endian):
 * | Offset | Bytes | Field |
 * | 0 | 1 | 0x20 | position (0 = data 0, 1 = data 1, 2 = parity) |
 * | 1 | 2 | network ID |
 * | 3 | 6 | Base epoch (48-bit, non-zero) |
 * | 9 | 4 | slot number |
 * | 13 | 226 | ciphertext of the cell |
 * | 239 | 16 | GCM tag |
 * Bytes 0-12 are the associated data; nonce = epoch | slot | position | 0x02.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "core/Aead.h"

namespace rtklora {
namespace frame {

constexpr size_t kPacketBytes = 255;           ///< Whole frame (radio payload).
constexpr size_t kHeaderBytes = 13;            ///< Authenticated header.
constexpr size_t kCellBytes = 226;             ///< Encrypted cell.
constexpr size_t kCellDataBytes = kCellBytes - 2; ///< Payload bytes per cell (224).
constexpr uint8_t kNoMessageStart = 0xff;      ///< Cell holds no frame start.
constexpr uint64_t kMaxEpoch = (static_cast<uint64_t>(1) << 48) - 1;

/** Packet position within a slot. */
enum class Position : uint8_t
{
    Data0 = 0,
    Data1 = 1,
    Parity = 2
};

/** Clear-text header of a frame. */
struct Header
{
    uint16_t network;
    uint64_t epoch;
    uint32_t slot;
    Position position;
};

/**
 * @brief One cell: byte 0 = count (0-224), byte 1 = offset of the first frame start in the data
 *        (or kNoMessageStart), bytes 2-225 = data, zero-padded.
 */
struct Cell
{
    uint8_t bytes[kCellBytes];
    uint8_t count() const { return bytes[0]; }
    uint8_t firstMessageStart() const { return bytes[1]; }
    const uint8_t *data() const { return bytes + 2; }
};

/** Build a data cell. Returns false if @p size > 224 or the start offset is outside the data. */
bool makeDataCell(const uint8_t *data, size_t size, uint8_t firstMessageStart, Cell &cell);

/** Parity cell = byte-wise XOR of the two data cells. */
Cell makeParityCell(const Cell &first, const Cell &second);

/** True if @p cell is a well-formed data cell (count, offset and zero padding). */
bool validDataCell(const Cell &cell);

/** Read and check the clear header without authenticating it. */
bool readHeader(const uint8_t *packet, size_t size, Header &header);

/** Seal one cell into a 255-byte packet. */
bool seal(const Header &header, const Cell &cell, const uint8_t key[kKeyBytes], Aead &aead,
          uint8_t packet[kPacketBytes]);

/** Authenticate and decrypt a packet for @p network. Header and cell are untouched on failure. */
bool open(const uint8_t *packet, size_t size, uint16_t network, const uint8_t key[kKeyBytes], Aead &aead,
          Header &header, Cell &cell);

/**
 * @brief Collects the packets of one slot and rebuilds both data cells from any two of the three.
 */
class SlotDecoder
{
  public:
    /** Start a slot. The caller has already checked the epoch and slot are live. */
    void begin(uint16_t network, uint64_t epoch, uint32_t slot);

    /** Offer a packet. Returns true if it belonged to this slot and authenticated. */
    bool accept(const uint8_t *packet, size_t size, const uint8_t key[kKeyBytes], Aead &aead);

    /** Bit mask of positions accepted so far (bit 0 = data 0, bit 1 = data 1, bit 2 = parity). */
    uint8_t received() const { return _received; }

    /**
     * @brief End the slot. Returns a mask of the data cells delivered (bit 0, bit 1);
     *        a missing data cell is rebuilt from the other and the parity cell.
     * @param recovered Set true if parity was used.
     */
    uint8_t finish(Cell &first, Cell &second, bool &recovered);

    bool active() const { return _active; }

  private:
    Header _expected{};
    Cell _cells[3]{};
    uint8_t _received = 0;
    bool _active = false;
};

} // namespace frame
} // namespace rtklora
