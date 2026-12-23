#include "core/Keys.h"

#include <string.h>

namespace rtklora {

namespace {
// Published constant: the default key is public by design (see Keys.h).
const uint8_t kDefaultKeyMaster[kKeyBytes] = {0x52, 0x54, 0x4b, 0x20, 0x4c, 0x6f, 0x52, 0x61,
                                              0x20, 0x76, 0x34, 0x20, 0x44, 0x45, 0x46, 0x30}; // "RTK LoRa v4 DEF0"

int hexValue(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}
} // namespace

uint16_t networkFromFrequencyKHz(uint32_t kHz)
{
    return static_cast<uint16_t>(kHz % 65521u + 1u);
}

void defaultKey(uint16_t network, uint8_t key[kKeyBytes])
{
    uint8_t block[16] = {'R', 'T', 'K', 'L', 'o', 'R', 'a', '4', 0, 0, 'D', 'E', 'F', 'K', 'E', 'Y'};
    block[8] = static_cast<uint8_t>(network);
    block[9] = static_cast<uint8_t>(network >> 8);
    aes128EncryptBlock(kDefaultKeyMaster, block, key);
}

bool parseHex(const char *text, uint8_t *out, size_t bytes)
{
    if (!text || strlen(text) != bytes * 2)
        return false;
    for (size_t i = 0; i < bytes; ++i)
    {
        const int hi = hexValue(text[2 * i]);
        const int lo = hexValue(text[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return false;
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

void formatHex(const uint8_t *in, size_t bytes, char *out)
{
    static const char digits[] = "0123456789ABCDEF";
    for (size_t i = 0; i < bytes; ++i)
    {
        out[2 * i] = digits[in[i] >> 4];
        out[2 * i + 1] = digits[in[i] & 15];
    }
    out[2 * bytes] = 0;
}

} // namespace rtklora
