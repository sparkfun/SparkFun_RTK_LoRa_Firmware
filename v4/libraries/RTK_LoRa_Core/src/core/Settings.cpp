#include "core/Settings.h"

#include <string.h>
#include "core/Crc.h"
#include "core/Keys.h"
#include "core/LongFrame.h"

namespace rtklora {

Settings Settings::defaults(const BoardProfile &board)
{
    Settings s;
    s.role = Role::Rover;
    s.power = board.defaultPower;
    s.frqKHz[0] = s.frqKHz[1] = board.defaultFrqKHz;
    s.dataPort = board.defaultDataPort;
    s.network = 0;
    s.keySet = false;
    memset(s.key, 0, sizeof(s.key));
    s.autoSeconds = board.defaultAuto;
    s.payload = PayloadMode::Rtcm3;
    s.serialSpeed = board.defaultSerialSpeed;
    return s;
}

bool validSerialSpeed(uint32_t baud)
{
    static const uint32_t kSpeeds[] = {2400, 4800, 9600, 14400, 19200, 38400, 57600, 115200};
    for (uint32_t v : kSpeeds)
        if (v == baud)
            return true;
    return false;
}

uint16_t Settings::effectiveNetwork() const
{
    return network ? network : networkFromFrequencyKHz(frqKHz[0]);
}

void Settings::effectiveKey(uint8_t out[kKeyBytes]) const
{
    if (keySet)
        memcpy(out, key, kKeyBytes);
    else
        defaultKey(effectiveNetwork(), out);
}

bool Settings::operator==(const Settings &o) const
{
    return role == o.role && power == o.power && frqKHz[0] == o.frqKHz[0] && frqKHz[1] == o.frqKHz[1] &&
           dataPort == o.dataPort && network == o.network && keySet == o.keySet &&
           memcmp(key, o.key, kKeyBytes) == 0 && autoSeconds == o.autoSeconds && payload == o.payload &&
           serialSpeed == o.serialSpeed && diagSeconds == o.diagSeconds;
}

namespace record {
namespace {
void put16(uint8_t *p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}
void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint16_t get16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}
uint32_t get32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}
} // namespace

// Layout 1: 0 magic(4) 4 layout(2) 6 role 7 power 8 frq tx(4) 12 frq rx(4) 16 dprt 17 keySet
//           18 network(2) 20 key(16) 36 auto 37 payload 38..59 zero 60 crc32(4)
void encode(const Settings &s, uint8_t out[kBytes])
{
    memset(out, 0, kBytes);
    put32(out, kMagic);
    put16(out + 4, kLayout);
    out[6] = static_cast<uint8_t>(s.role);
    out[7] = static_cast<uint8_t>(s.power);
    put32(out + 8, s.frqKHz[0]);
    put32(out + 12, s.frqKHz[1]);
    out[16] = s.dataPort;
    out[17] = s.keySet ? 1 : 0;
    put16(out + 18, s.network);
    memcpy(out + 20, s.key, kKeyBytes);
    out[36] = s.autoSeconds;
    out[37] = static_cast<uint8_t>(s.payload);
    put32(out + 38, s.serialSpeed); // added in Phase 3 in a byte that was zero: layout 1 still reads
    out[42] = s.diagSeconds;        // added in 0.4.0, likewise (0 = off in older records)
    put32(out + kBytes - 4, crc32(out, kBytes - 4));
}

bool decode(const uint8_t in[kBytes], Settings &s)
{
    if (get32(in) != kMagic || get16(in + 4) != kLayout || get32(in + kBytes - 4) != crc32(in, kBytes - 4))
        return false;
    if (in[6] > 1 || in[17] > 1 || in[37] > 1)
        return false;
    Settings t;
    t.role = static_cast<Role>(in[6]);
    t.power = static_cast<int8_t>(in[7]);
    t.frqKHz[0] = get32(in + 8);
    t.frqKHz[1] = get32(in + 12);
    t.dataPort = in[16];
    t.keySet = in[17] != 0;
    t.network = get16(in + 18);
    memcpy(t.key, in + 20, kKeyBytes);
    t.autoSeconds = in[36];
    t.payload = static_cast<PayloadMode>(in[37]);
    t.serialSpeed = get32(in + 38); // 0 in records written before Phase 3; SettingsManager::load() fixes it
    t.diagSeconds = in[42] <= kMaxDiagSeconds ? in[42] : 0;
    s = t;
    return true;
}
} // namespace record

SettingsManager::SettingsManager(const BoardProfile &board, SettingsStorage &storage)
    : _board(board), _storage(storage), _current(Settings::defaults(board))
{
}

bool SettingsManager::load()
{
    uint8_t buf[record::kBytes];
    Settings s;
    if (_storage.read(buf, sizeof(buf)) && record::decode(buf, s))
    {
        s.power = clampPower(s.power);
        if (_board.defaultSerialSpeed == 0)
            s.serialSpeed = 0;
        else if (!validSerialSpeed(s.serialSpeed))
            s.serialSpeed = _board.defaultSerialSpeed;
        _current = s;
        return true;
    }
    _current = Settings::defaults(_board);
    return false;
}

bool SettingsManager::save()
{
    uint8_t now[record::kBytes];
    uint8_t stored[record::kBytes];
    record::encode(_current, now);
    if (_storage.read(stored, sizeof(stored)) && memcmp(now, stored, sizeof(now)) == 0)
        return true;
    if (!_storage.write(now, sizeof(now)))
        return false;
    _writes++;
    return true;
}

int8_t SettingsManager::clampPower(int value) const
{
    if (value < _board.minPower)
        return _board.minPower;
    if (value > _board.maxPower)
        return _board.maxPower;
    return static_cast<int8_t>(value);
}

constexpr uint64_t EpochStore::kBlock;
constexpr uint64_t EpochStore::kFreshLow;
constexpr uint64_t EpochStore::kFreshHigh;

uint64_t EpochStore::next()
{
    if (!_loaded)
    {
        uint64_t limit = 0;
        _fresh = !_storage.read(limit) || limit > frame::kMaxEpoch;
        if (_fresh)
        {
            const uint64_t r = _storage.freshStart();
            limit = r ? kFreshLow + r % (kFreshHigh - kFreshLow) : 0;
        }
        _next = limit + 1; // everything up to the stored limit may have been used before a reset
        _limit = limit;
        _loaded = true;
    }
    if (_next > frame::kMaxEpoch)
        return 0;
    if (_next > _limit)
    {
        uint64_t limit = _next + kBlock - 1;
        if (limit > frame::kMaxEpoch)
            limit = frame::kMaxEpoch;
        if (!_storage.write(limit))
            return 0;
        _writes++;
        _limit = limit;
    }
    return _next++;
}

} // namespace rtklora
