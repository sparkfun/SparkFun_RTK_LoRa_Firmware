#include "core/LongFrame.h"

#include <string.h>

namespace rtklora {
namespace frame {
namespace {

constexpr uint8_t kVersionBits = 0x20; // protocol version 2 in bits 7..2 (0x20 >> 4)
static_assert(kHeaderBytes + kCellBytes + kTagBytes == kPacketBytes, "Long-frame wire length");

void writeLe(uint8_t *out, uint64_t value, size_t size)
{
    for (size_t i = 0; i < size; ++i)
        out[i] = static_cast<uint8_t>(value >> (i * 8));
}

uint64_t readLe(const uint8_t *in, size_t size)
{
    uint64_t v = 0;
    for (size_t i = 0; i < size; ++i)
        v |= static_cast<uint64_t>(in[i]) << (i * 8);
    return v;
}

bool validHeader(const Header &h)
{
    return h.network && h.epoch && h.epoch <= kMaxEpoch &&
           static_cast<uint8_t>(h.position) <= static_cast<uint8_t>(Position::Parity);
}

bool validOffset(size_t count, uint8_t firstMessageStart)
{
    return firstMessageStart == kNoMessageStart || firstMessageStart < count;
}

void makeNonce(const uint8_t *wireHeader, uint8_t *nonce)
{
    memcpy(nonce, wireHeader + 3, 10); // epoch (6) + slot (4)
    nonce[10] = wireHeader[0] & 3;
    nonce[11] = 0x02;
}

} // namespace

bool validDataCell(const Cell &cell)
{
    if (cell.count() > kCellDataBytes || !validOffset(cell.count(), cell.firstMessageStart()))
        return false;
    for (size_t i = cell.count(); i < kCellDataBytes; ++i)
        if (cell.data()[i] != 0)
            return false;
    return true;
}

bool readHeader(const uint8_t *packet, size_t size, Header &header)
{
    if (!packet || size != kPacketBytes || (packet[0] & 0xfc) != kVersionBits)
        return false;
    Header h;
    h.position = static_cast<Position>(packet[0] & 3);
    h.network = static_cast<uint16_t>(readLe(packet + 1, 2));
    h.epoch = readLe(packet + 3, 6);
    h.slot = static_cast<uint32_t>(readLe(packet + 9, 4));
    if (!validHeader(h))
        return false;
    header = h;
    return true;
}

bool makeDataCell(const uint8_t *data, size_t size, uint8_t firstMessageStart, Cell &cell)
{
    if (size > kCellDataBytes || (size && !data) || !validOffset(size, firstMessageStart))
        return false;
    if (size)
        memmove(cell.bytes + 2, data, size);
    memset(cell.bytes + 2 + size, 0, kCellDataBytes - size);
    cell.bytes[0] = static_cast<uint8_t>(size);
    cell.bytes[1] = firstMessageStart;
    return true;
}

Cell makeParityCell(const Cell &first, const Cell &second)
{
    Cell parity;
    for (size_t i = 0; i < kCellBytes; ++i)
        parity.bytes[i] = first.bytes[i] ^ second.bytes[i];
    return parity;
}

bool seal(const Header &header, const Cell &cell, const uint8_t key[kKeyBytes], Aead &aead,
          uint8_t packet[kPacketBytes])
{
    if (!packet || !key || !validHeader(header) || (header.position != Position::Parity && !validDataCell(cell)))
        return false;
    packet[0] = kVersionBits | static_cast<uint8_t>(header.position);
    writeLe(packet + 1, header.network, 2);
    writeLe(packet + 3, header.epoch, 6);
    writeLe(packet + 9, header.slot, 4);
    uint8_t nonce[kNonceBytes];
    makeNonce(packet, nonce);
    return aead.seal(key, nonce, packet, kHeaderBytes, cell.bytes, kCellBytes, packet + kHeaderBytes,
                     packet + kHeaderBytes + kCellBytes);
}

bool open(const uint8_t *packet, size_t size, uint16_t network, const uint8_t key[kKeyBytes], Aead &aead,
          Header &header, Cell &cell)
{
    Header candidate;
    if (!key || !readHeader(packet, size, candidate) || candidate.network != network)
        return false;
    uint8_t nonce[kNonceBytes];
    makeNonce(packet, nonce);
    Cell plain;
    if (!aead.open(key, nonce, packet, kHeaderBytes, packet + kHeaderBytes, kCellBytes,
                   packet + kHeaderBytes + kCellBytes, plain.bytes))
        return false;
    if (candidate.position != Position::Parity && !validDataCell(plain))
        return false;
    header = candidate;
    cell = plain;
    return true;
}

void SlotDecoder::begin(uint16_t network, uint64_t epoch, uint32_t slot)
{
    _expected.network = network;
    _expected.epoch = epoch;
    _expected.slot = slot;
    _expected.position = Position::Data0;
    _received = 0;
    _active = validHeader(_expected);
}

bool SlotDecoder::accept(const uint8_t *packet, size_t size, const uint8_t key[kKeyBytes], Aead &aead)
{
    Header h;
    if (!_active || !readHeader(packet, size, h) || h.network != _expected.network || h.epoch != _expected.epoch ||
        h.slot != _expected.slot)
        return false;
    const uint8_t position = static_cast<uint8_t>(h.position);
    const uint8_t bit = static_cast<uint8_t>(1u << position);
    if ((_received & bit) || !open(packet, size, _expected.network, key, aead, h, _cells[position]))
        return false;
    _received |= bit;
    return true;
}

uint8_t SlotDecoder::finish(Cell &first, Cell &second, bool &recovered)
{
    recovered = false;
    if (!_active)
        return 0;
    _active = false;
    uint8_t dataMask = _received & 3;
    if ((_received & 4) && (dataMask == 1 || dataMask == 2))
    {
        const uint8_t present = dataMask == 1 ? 0 : 1;
        const uint8_t missing = 1 - present;
        _cells[missing] = makeParityCell(_cells[present], _cells[2]);
        if (validDataCell(_cells[missing]))
        {
            dataMask = 3;
            recovered = true;
        }
    }
    if (dataMask & 1)
        first = _cells[0];
    if (dataMask & 2)
        second = _cells[1];
    return dataMask;
}

} // namespace frame
} // namespace rtklora
