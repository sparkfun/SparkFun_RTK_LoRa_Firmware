/**
 * @file Settings.h
 * @brief Stored settings, board profiles and the flash record format (Protocol spec section 10).
 *
 * Changes made by AT commands live in RAM until saved (`AT+SAVE`, or `AT+SAVE=1` then `AT+TRANS`).
 * A save writes flash only when the stored record differs, to limit wear.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "core/Aead.h"
#include "core/Payload.h"

namespace rtklora {

/** Link role, as `AT+MODE`. */
enum class Role : uint8_t
{
    Base = 0, ///< Transmit.
    Rover = 1 ///< Receive.
};

/** Fixed facts about one board build, supplied by the board sketch. */
struct BoardProfile
{
    const char *name;        ///< Shown by ATI, e.g. "SparkFun RTK Torch".
    int8_t minPower;         ///< Lowest `AT+PWR` drive (dBm into the PA).
    int8_t maxPower;         ///< Highest `AT+PWR` drive (the conducted-power cap).
    int8_t defaultPower;     ///< Factory `AT+PWR`.
    uint8_t defaultAuto;     ///< Factory `AT+AUTO` seconds (0 = off).
    uint8_t defaultDataPort; ///< Factory `AT+DPRT`.
    bool hasDataPortChoice;  ///< `AT+DPRT` selects a second UART (Torch, Facet FP).
    uint32_t defaultFrqKHz;  ///< Factory `AT+FRQ` (seeds the network ID).
    uint32_t defaultSerialSpeed; ///< Factory `AT+SERIALSPEED` (LoRaSerial header); 0 = not configurable.
};

/** Baud rates `AT+SERIALSPEED` accepts (the original LoRaSerial firmware's list). */
bool validSerialSpeed(uint32_t baud);

/** Everything `AT+SAVE` stores. */
struct Settings
{
    Role role = Role::Rover;
    int8_t power = 0;
    uint32_t frqKHz[2] = {910000, 910000}; ///< `AT+FRQ` tx and rx, kHz (compatibility; seeds network).
    uint8_t dataPort = 0;
    uint16_t network = 0;                  ///< `AT+NET`; 0 = derive from `AT+FRQ`.
    bool keySet = false;                   ///< false = public default key for the network.
    uint8_t key[kKeyBytes] = {};
    uint8_t autoSeconds = 0;               ///< `AT+AUTO`.
    PayloadMode payload = PayloadMode::Rtcm3;
    uint32_t serialSpeed = 0;              ///< `AT+SERIALSPEED` (LoRaSerial Serial1); 0 = board has none.
    uint8_t diagSeconds = 0;               ///< `AT+DIAG`: a `$PRTKD` status sentence on the data port every n s (0 = off).

    /** Factory defaults for a board. */
    static Settings defaults(const BoardProfile &board);

    /** Network ID in use: `AT+NET` if set, else derived from the first `AT+FRQ` value. */
    uint16_t effectiveNetwork() const;

    /** Traffic key in use: the set key, else the public default key for effectiveNetwork(). */
    void effectiveKey(uint8_t out[kKeyBytes]) const;

    bool operator==(const Settings &other) const;
    bool operator!=(const Settings &other) const { return !(*this == other); }
};

/** Persistent storage for one settings record (a flash page or emulated EEPROM). */
class SettingsStorage
{
  public:
    virtual ~SettingsStorage() {}
    /** Read @p length bytes of the stored record; false if nothing could be read. */
    virtual bool read(uint8_t *data, size_t length) = 0;
    /** Replace the stored record. */
    virtual bool write(const uint8_t *data, size_t length) = 0;
};

/** Record layout. Bump kLayout if the field list changes; an unknown layout loads defaults. */
namespace record {
constexpr uint32_t kMagic = 0x534C3452; ///< "R4LS" little-endian.
constexpr uint16_t kLayout = 1;
constexpr size_t kBytes = 64;           ///< Fixed record size, CRC-32 in the last 4 bytes.
constexpr uint8_t kMaxDiagSeconds = 60; ///< Longest `AT+DIAG` interval.

/** Serialise. Unused bytes are zero. */
void encode(const Settings &s, uint8_t out[kBytes]);
/** Parse and check magic, layout and CRC; false leaves @p s unchanged. */
bool decode(const uint8_t in[kBytes], Settings &s);
} // namespace record

/** RAM settings plus load and save-if-changed. */
class SettingsManager
{
  public:
    SettingsManager(const BoardProfile &board, SettingsStorage &storage);

    /** Load from storage; defaults (not saved) if the record is missing or bad. Returns true if loaded. */
    bool load();

    /** Write the RAM settings if they differ from storage. Returns false on a write error. */
    bool save();

    /** Replace RAM settings with factory defaults (not saved). */
    void restoreDefaults() { _current = Settings::defaults(_board); }

    Settings &current() { return _current; }
    const Settings &current() const { return _current; }
    const BoardProfile &board() const { return _board; }

    /** Clamp a requested drive to the board limits. */
    int8_t clampPower(int value) const;

    uint32_t writes() const { return _writes; }

  private:
    const BoardProfile &_board;
    SettingsStorage &_storage;
    Settings _current;
    uint32_t _writes = 0;
};

/**
 * @brief Base epoch allocator (Protocol spec section 5): strictly increasing across resets and power
 *        cuts, so a nonce is never reused under one key. Reserves epochs in blocks of kBlock per write.
 */
class EpochStore
{
  public:
    static constexpr uint64_t kBlock = 256;

    /** Lowest and highest fresh starting points (see Storage::freshStart()). */
    static constexpr uint64_t kFreshLow = static_cast<uint64_t>(1) << 44;
    static constexpr uint64_t kFreshHigh = static_cast<uint64_t>(1) << 47;

    /** Storage for the reserved limit (8 bytes). */
    class Storage
    {
      public:
        virtual ~Storage() {}
        virtual bool read(uint64_t &limit) = 0;
        virtual bool write(uint64_t limit) = 0;
        /**
         * @brief A random 64-bit value, used when no valid limit is stored.
         *
         * Nothing stored means a new board, a reflash that erased the store, or a power cut while it was
         * written. Epochs used before then may not be known, and restarting at 1 could repeat an AES-GCM
         * nonce under the same key, so the store starts from a random point in [2^44, 2^47) instead.
         * Return 0 if no randomness is available (then the count starts at 1, as on a new board).
         */
        virtual uint64_t freshStart() { return 0; }
    };

    explicit EpochStore(Storage &storage) : _storage(storage) {}

    /** Next epoch for a Base start; 0 if storage failed (the Base must not transmit). */
    uint64_t next();

    uint32_t writes() const { return _writes; }

    /** True if the last load found no valid stored limit (the count then started fresh). */
    bool startedFresh() const { return _fresh; }

  private:
    Storage &_storage;
    uint64_t _next = 0;
    uint64_t _limit = 0;
    bool _loaded = false;
    bool _fresh = false;
    uint32_t _writes = 0;
};

} // namespace rtklora
