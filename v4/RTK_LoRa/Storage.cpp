#include "Storage.h"

#include <string.h>

#if defined(RTK_RADIO_STM32WL)
#include <EEPROM.h> // provides the buffered eeprom_* functions

namespace {
constexpr size_t kSettingsAt = 0;
constexpr size_t kEpochAt = rtklora::record::kBytes;
constexpr uint32_t kEpochMagic = 0x48434F45; // "EOCH"

void readBytes(size_t at, uint8_t *out, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        out[i] = eeprom_read_byte(at + i);
}

void writeBytes(size_t at, const uint8_t *in, size_t n)
{
    eeprom_buffer_fill(); // keep the other record in the page
    for (size_t i = 0; i < n; ++i)
        eeprom_buffered_write_byte(at + i, in[i]);
    eeprom_buffer_flush();
}
} // namespace

bool FlashSettings::read(uint8_t *data, size_t length)
{
    readBytes(kSettingsAt, data, length);
    return true; // the record's own magic and CRC decide whether it is valid
}

bool FlashSettings::write(const uint8_t *data, size_t length)
{
    writeBytes(kSettingsAt, data, length);
    uint8_t back[rtklora::record::kBytes];
    readBytes(kSettingsAt, back, length);
    return memcmp(back, data, length) == 0;
}

bool FlashEpoch::read(uint64_t &limit)
{
    uint8_t b[12];
    readBytes(kEpochAt, b, sizeof(b));
    uint32_t magic = 0;
    uint64_t v = 0;
    for (int i = 0; i < 4; ++i)
        magic |= static_cast<uint32_t>(b[i]) << (8 * i);
    for (int i = 0; i < 8; ++i)
        v |= static_cast<uint64_t>(b[4 + i]) << (8 * i);
    if (magic != kEpochMagic)
        return false;
    limit = v;
    return true;
}

bool FlashEpoch::write(uint64_t limit)
{
    uint8_t b[12];
    for (int i = 0; i < 4; ++i)
        b[i] = static_cast<uint8_t>(kEpochMagic >> (8 * i));
    for (int i = 0; i < 8; ++i)
        b[4 + i] = static_cast<uint8_t>(limit >> (8 * i));
    writeBytes(kEpochAt, b, sizeof(b));
    uint64_t back = 0;
    return read(back) && back == limit;
}

uint32_t storageImageEnd() { return 0; }
uint32_t storageFirstRow() { return 0; }

#else // SAMD21 (LoRaSerial)

// Two 256-byte NVM rows at the top of the 256 KB flash, one per record, so saving the settings never
// erases the epoch limit and the reverse. The image (about 80 KB from 0x2000) must end below them;
// imageClear() checks that before any erase.
//   0x3FE00  epoch limit (magic + 64-bit value)
//   0x3FF00  settings record (64 bytes)
// A row erase stalls the CPU for a few ms: it only happens with the link stopped (AT+SAVE, AT+TRANS, start).
// Reprogramming the board (UF2 / SAM-BA from 0x2000) erases both rows: settings return to defaults and the
// epoch count starts again from a random point (EpochStore::Storage::freshStart()).

extern "C" uint32_t __etext;
extern "C" uint32_t __data_start__;
extern "C" uint32_t __data_end__;

namespace {
constexpr uint32_t kRowBytes = 256;
constexpr uint32_t kPageBytes = 64;
constexpr uint32_t kFlashEnd = 0x40000;
constexpr uint32_t kSettingsRow = kFlashEnd - kRowBytes;
constexpr uint32_t kEpochRow = kFlashEnd - 2 * kRowBytes;
constexpr uint32_t kEpochMagic = 0x48434F45; // "EOCH"

uint32_t imageEnd()
{
    const uint32_t data = reinterpret_cast<uint32_t>(&__data_end__) - reinterpret_cast<uint32_t>(&__data_start__);
    return reinterpret_cast<uint32_t>(&__etext) + data;
}

bool imageClear() { return imageEnd() <= kEpochRow; }

void nvmWait()
{
    while (!NVMCTRL->INTFLAG.bit.READY)
    {
    }
}

void nvmCommand(uint32_t command, uint32_t address)
{
    nvmWait();
    NVMCTRL->STATUS.reg = NVMCTRL_STATUS_MASK; // clear old errors
    NVMCTRL->ADDR.reg = address / 2;           // 16-bit word address
    NVMCTRL->CTRLA.reg = NVMCTRL_CTRLA_CMDEX_KEY | command;
    nvmWait();
}

/** Erase @p row and write @p n bytes (the rest of the row reads 0xFF). Returns true if it reads back. */
bool writeRow(uint32_t row, const uint8_t *data, size_t n)
{
    if (!imageClear() || n > kRowBytes)
        return false;
    const uint32_t ctrlb = NVMCTRL->CTRLB.reg;
    NVMCTRL->CTRLB.reg = ctrlb | NVMCTRL_CTRLB_MANW | NVMCTRL_CTRLB_CACHEDIS; // manual page writes, no cache
    nvmCommand(NVMCTRL_CTRLA_CMD_ER, row);
    for (uint32_t page = 0; page < kRowBytes / kPageBytes; ++page)
    {
        const uint32_t base = page * kPageBytes;
        if (base >= n)
            break;
        nvmCommand(NVMCTRL_CTRLA_CMD_PBC, 0);
        volatile uint32_t *dst = reinterpret_cast<volatile uint32_t *>(row + base);
        for (uint32_t w = 0; w < kPageBytes / 4; ++w)
        {
            uint32_t word = 0xFFFFFFFFu;
            for (uint32_t b = 0; b < 4; ++b)
            {
                const size_t at = base + w * 4 + b;
                if (at < n)
                    word = (word & ~(0xFFu << (8 * b))) | (static_cast<uint32_t>(data[at]) << (8 * b));
            }
            dst[w] = word; // the page buffer takes 32-bit writes only
        }
        nvmCommand(NVMCTRL_CTRLA_CMD_WP, row + base);
    }
    nvmCommand(NVMCTRL_CTRLA_CMD_INVALL, 0);
    NVMCTRL->CTRLB.reg = ctrlb;
    return memcmp(reinterpret_cast<const void *>(row), data, n) == 0;
}

void readRow(uint32_t row, uint8_t *out, size_t n) { memcpy(out, reinterpret_cast<const void *>(row), n); }
} // namespace

bool FlashSettings::read(uint8_t *data, size_t length)
{
    if (length > kRowBytes)
        return false;
    readRow(kSettingsRow, data, length);
    return true; // the record's own magic and CRC decide whether it is valid
}

bool FlashSettings::write(const uint8_t *data, size_t length) { return writeRow(kSettingsRow, data, length); }

bool FlashEpoch::read(uint64_t &limit)
{
    uint8_t b[12];
    readRow(kEpochRow, b, sizeof(b));
    uint32_t magic = 0;
    uint64_t v = 0;
    for (int i = 0; i < 4; ++i)
        magic |= static_cast<uint32_t>(b[i]) << (8 * i);
    for (int i = 0; i < 8; ++i)
        v |= static_cast<uint64_t>(b[4 + i]) << (8 * i);
    if (magic != kEpochMagic)
        return false;
    limit = v;
    return true;
}

bool FlashEpoch::write(uint64_t limit)
{
    uint8_t b[12];
    for (int i = 0; i < 4; ++i)
        b[i] = static_cast<uint8_t>(kEpochMagic >> (8 * i));
    for (int i = 0; i < 8; ++i)
        b[4 + i] = static_cast<uint8_t>(limit >> (8 * i));
    return writeRow(kEpochRow, b, sizeof(b));
}

uint32_t storageImageEnd() { return imageEnd(); }
uint32_t storageFirstRow() { return kEpochRow; }

#endif

uint64_t FlashEpoch::freshStart() { return rtkEntropy64(); }
