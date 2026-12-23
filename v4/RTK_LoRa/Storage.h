/**
 * @file Storage.h
 * @brief Flash storage for the settings record and the Base epoch limit.
 *
 * STM32WLE5: the STM32duino emulated EEPROM (the last 2 KB flash page), written through its buffered
 * API so one save is one page erase and program. Layout: bytes 0-63 settings record, 64-75 epoch limit
 * (magic + 64-bit value).
 * SAMD21 (LoRaSerial): two NVM rows at the top of flash, 0x3FE00 epoch limit, 0x3FF00 settings record.
 *
 * When no valid epoch limit is stored, the count starts from a random point (rtkEntropy64(), from the
 * radio's noise, the chip's unique ID and the time since reset), so a reflash cannot repeat a nonce.
 */
#pragma once

#include "BoardConfig.h"

class FlashSettings : public rtklora::SettingsStorage
{
  public:
    bool read(uint8_t *data, size_t length) override;
    bool write(const uint8_t *data, size_t length) override;
};

class FlashEpoch : public rtklora::EpochStore::Storage
{
  public:
    bool read(uint64_t &limit) override;
    bool write(uint64_t limit) override;
    uint64_t freshStart() override;
};

/** 64 random bits for a fresh epoch start (Firmware.cpp: radio noise + unique ID + time). 0 = none. */
uint64_t rtkEntropy64();

/** SAMD21: end of the image in flash and the first storage row, for ATI (0 on STM32). */
uint32_t storageImageEnd();
uint32_t storageFirstRow();
