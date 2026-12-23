#include "core/AtCommands.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include "core/Hop.h"
#include "core/Keys.h"
#include "core/Timing.h"
#include "core/Version.h"

namespace rtklora {

constexpr size_t LineAssembler::kMaxLine;

// ---------------------------------------------------------------- LineAssembler

void LineAssembler::reset()
{
    _len = 0;
    _ready = false;
    _discard = false;
    _line[0] = 0;
}

bool LineAssembler::push(uint8_t byte)
{
    if (_ready)
    {
        _len = 0;
        _ready = false;
    }
    if (byte == '\r' || byte == '\n')
    {
        if (_discard)
        {
            _discard = false;
            _len = 0;
            return false;
        }
        if (_len == 0)
            return false; // blank line or the LF of a CRLF
        _line[_len] = 0;
        _ready = true;
        return true;
    }
    if (_discard)
        return false;
    if (_len >= kMaxLine)
    {
        _discard = true;
        _overflows++;
        _len = 0;
        return false;
    }
    _line[_len++] = static_cast<char>(byte);
    return false;
}

// ---------------------------------------------------------------- helpers

namespace {

bool equalsNoCase(const char *a, size_t aLen, const char *b)
{
    if (strlen(b) != aLen)
        return false;
    for (size_t i = 0; i < aLen; ++i)
        if (toupper(static_cast<unsigned char>(a[i])) != toupper(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}

bool parseLong(const char *text, long lo, long hi, long &value)
{
    if (!text || !*text)
        return false;
    char *end = nullptr;
    const long v = strtol(text, &end, 10);
    while (end && (*end == ' ' || *end == '\t'))
        ++end;
    if (!end || *end != 0 || v < lo || v > hi)
        return false;
    value = v;
    return true;
}

bool parseHexWord(const char *text, uint16_t &value)
{
    const size_t n = strlen(text);
    if (n == 0 || n > 4)
        return false;
    uint32_t v = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const char c = text[i];
        int d;
        if (c >= '0' && c <= '9')
            d = c - '0';
        else if (c >= 'a' && c <= 'f')
            d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            d = c - 'A' + 10;
        else
            return false;
        v = (v << 4) | static_cast<uint32_t>(d);
    }
    value = static_cast<uint16_t>(v);
    return true;
}

} // namespace

bool parseMHzToKHz(const char *text, uint32_t &kHz)
{
    if (!text || !isdigit(static_cast<unsigned char>(*text)))
        return false;
    uint32_t whole = 0;
    while (isdigit(static_cast<unsigned char>(*text)))
    {
        whole = whole * 10 + static_cast<uint32_t>(*text++ - '0');
        if (whole > 4000)
            return false;
    }
    uint32_t frac = 0;
    int digits = 0;
    if (*text == '.')
    {
        ++text;
        while (isdigit(static_cast<unsigned char>(*text)))
        {
            if (++digits > 3)
                return false;
            frac = frac * 10 + static_cast<uint32_t>(*text++ - '0');
        }
    }
    if (*text != 0)
        return false;
    while (digits < 3)
    {
        frac *= 10;
        ++digits;
    }
    kHz = whole * 1000 + frac;
    return true;
}

// ---------------------------------------------------------------- CommandProcessor

void CommandProcessor::ok(const char *line, Reply &reply)
{
    reply.appendf("%s\r\n\r\nOK\r\n", line);
}

void CommandProcessor::error(const char *line, Reply &reply)
{
    reply.appendf("%s\r\n\r\nERROR\r\n", line);
}

void CommandProcessor::attributes(Reply &r)
{
    const Settings &s = _settings.current();
    r.append("RADIO_ATTR:\r\n");
    r.appendf("version: %u\r\n", 400u);
    r.appendf("mode:    %u\r\n", static_cast<unsigned>(s.role));
    r.appendf("freq tx: %lu\r\n", static_cast<unsigned long>(s.frqKHz[0]) * 1000ul);
    r.appendf("freq rx: %lu\r\n", static_cast<unsigned long>(s.frqKHz[1]) * 1000ul);
    r.appendf("bps:     %lu\r\n", static_cast<unsigned long>(kBitRate));
    r.appendf("bwid tx: %lu\r\n", static_cast<unsigned long>(kChannelSpacingHz / 1000));
    r.appendf("bwid rx: %lu\r\n", static_cast<unsigned long>(kChannelSpacingHz / 1000));
    r.appendf("power:   %d\r\n", s.power);
    r.appendf("dprt:    %u\r\n", s.dataPort);
    r.appendf("net:     %04X%s\r\n", s.effectiveNetwork(), s.network ? "" : " (from AT+FRQ)");
    r.appendf("key:     %s\r\n", s.keySet ? "set" : "default (public)");
    r.appendf("auto:    %u\r\n", s.autoSeconds);
    r.appendf("payload: %u\r\n", static_cast<unsigned>(s.payload));
    if (_settings.board().defaultSerialSpeed)
        r.appendf("serial:  %lu\r\n", static_cast<unsigned long>(s.serialSpeed));
    r.append("\r\nOK\r\n");
}

bool CommandProcessor::execute(const char *line, Reply &r)
{
    while (*line == ' ' || *line == '\t')
        ++line;
    if (!((line[0] == 'A' || line[0] == 'a') && (line[1] == 'T' || line[1] == 't')))
        return false;
    const char *cmd = line + 2;
    Settings &s = _settings.current();

    if (*cmd == 0)
    {
        ok(line, r);
        return true;
    }
    if ((cmd[0] == 'I' || cmd[0] == 'i') && cmd[1] == 0)
    {
        _host.info(r);
        r.append("\r\nOK\r\n");
        return true;
    }
    if (*cmd != '+')
    {
        if (_host.extension(line, r))
            return true;
        error(line, r);
        return true;
    }

    // Split "+NAME", "=value" or "?"
    const char *name = cmd + 1;
    size_t nameLen = 0;
    while (name[nameLen] && name[nameLen] != '=' && name[nameLen] != '?')
        ++nameLen;
    const bool query = name[nameLen] == '?' && name[nameLen + 1] == 0;
    const bool set = name[nameLen] == '=';
    const char *value = set ? name + nameLen + 1 : "";
    const bool bare = name[nameLen] == 0;

#define IS(n) equalsNoCase(name, nameLen, n)
    if (IS("V"))
    {
        if (!(query || bare))
        {
            error(line, r);
            return true;
        }
        r.appendf("version:%s\r\n\r\nOK\r\n", kVersionString);
        return true;
    }
    if (IS("MODE"))
    {
        long v;
        if (query)
            r.appendf("AT+MODE=%u\r\n\r\nOK\r\n", static_cast<unsigned>(s.role));
        else if (set && parseLong(value, 0, 1, v))
        {
            s.role = v ? Role::Rover : Role::Base;
            ok(line, r);
        }
        else
            error(line, r);
        return true;
    }
    if (IS("PWR"))
    {
        long v;
        if (query)
            r.appendf("AT+PWR=%d\r\n\r\nOK\r\n", s.power);
        else if (set && parseLong(value, -128, 127, v))
        {
            s.power = _settings.clampPower(static_cast<int>(v)); // out-of-range requests are clamped, as v3 accepted any value
            ok(line, r);
        }
        else
            error(line, r);
        return true;
    }
    if (IS("FRQ"))
    {
        if (query)
        {
            r.appendf("AT+FRQ=%lu.%03lu %lu.%03lu\r\n\r\nOK\r\n", static_cast<unsigned long>(s.frqKHz[0] / 1000),
                      static_cast<unsigned long>(s.frqKHz[0] % 1000), static_cast<unsigned long>(s.frqKHz[1] / 1000),
                      static_cast<unsigned long>(s.frqKHz[1] % 1000));
            return true;
        }
        char a[24] = {0}, b[24] = {0};
        const char *sp = set ? strchr(value, ' ') : nullptr;
        uint32_t tx = 0, rx = 0;
        bool good = set;
        if (good)
        {
            const size_t la = sp ? static_cast<size_t>(sp - value) : strlen(value);
            if (la == 0 || la >= sizeof(a))
                good = false;
            else
            {
                memcpy(a, value, la);
                good = parseMHzToKHz(a, tx);
            }
            if (good && sp)
            {
                while (*sp == ' ')
                    ++sp;
                if (strlen(sp) >= sizeof(b))
                    good = false;
                else
                {
                    strcpy(b, sp);
                    good = parseMHzToKHz(b, rx);
                }
            }
            else if (good)
                rx = tx;
        }
        if (good)
        {
            s.frqKHz[0] = tx;
            s.frqKHz[1] = rx;
            ok(line, r);
        }
        else
            error(line, r);
        return true;
    }
    if (IS("DPRT"))
    {
        long v;
        if (query)
            r.appendf("AT+DPRT=%u\r\n\r\nOK\r\n", s.dataPort);
        else if (set && parseLong(value, 0, 1, v))
        {
            s.dataPort = static_cast<uint8_t>(v);
            ok(line, r);
        }
        else
            error(line, r);
        return true;
    }
    if (IS("ATTR"))
    {
        if (query)
            attributes(r);
        else
            error(line, r);
        return true;
    }
    if (IS("TRANS"))
    {
        if (!bare)
        {
            error(line, r);
            return true;
        }
        if (_saveAtTrans)
        {
            _saveAtTrans = false;
            if (!_settings.save())
            {
                error(line, r);
                return true;
            }
        }
        ok(line, r);
        _host.enterDataMode();
        return true;
    }
    if (IS("SAVE"))
    {
        long v;
        if (bare)
        {
            if (_settings.save())
                ok(line, r);
            else
                error(line, r);
        }
        else if (query)
            r.appendf("AT+SAVE=%u\r\n\r\nOK\r\n", _saveAtTrans ? 1u : 0u);
        else if (set && parseLong(value, 0, 1, v))
        {
            _saveAtTrans = v != 0; // legacy v3 form: save once at the next AT+TRANS
            ok(line, r);
        }
        else
            error(line, r);
        return true;
    }
    if (IS("DEFAULT"))
    {
        if (bare)
        {
            _settings.restoreDefaults();
            ok(line, r);
        }
        else
            error(line, r);
        return true;
    }
    if (IS("SERIALSPEED"))
    {
        // LoRaSerial: baud rate of Serial1 (the TTL header). USB ignores it. The reply goes out at the old
        // speed; the board switches once it has been sent. Saved with AT+SAVE.
        long v;
        if (_settings.board().defaultSerialSpeed == 0)
            error(line, r);
        else if (query)
            r.appendf("AT+SERIALSPEED=%lu\r\n\r\nOK\r\n", static_cast<unsigned long>(s.serialSpeed));
        else if (set && parseLong(value, 1, 1000000, v) && validSerialSpeed(static_cast<uint32_t>(v)))
        {
            s.serialSpeed = static_cast<uint32_t>(v);
            ok(line, r);
        }
        else
            error(line, r);
        return true;
    }
    if (IS("AUTO"))
    {
        long v;
        if (query)
            r.appendf("AT+AUTO=%u\r\n\r\nOK\r\n", s.autoSeconds);
        else if (set && parseLong(value, 0, 60, v))
        {
            s.autoSeconds = static_cast<uint8_t>(v);
            ok(line, r);
        }
        else
            error(line, r);
        return true;
    }
    if (IS("NET"))
    {
        uint16_t v;
        if (query)
        {
            if (s.network)
                r.appendf("AT+NET=%04X\r\n\r\nOK\r\n", s.network);
            else
                r.appendf("AT+NET=0 (%04X from AT+FRQ)\r\n\r\nOK\r\n", s.effectiveNetwork());
        }
        else if (set && parseHexWord(value, v))
        {
            s.network = v; // 0 = derive from AT+FRQ again
            ok(line, r);
        }
        else
            error(line, r);
        return true;
    }
    if (IS("KEY"))
    {
        uint8_t k[kKeyBytes];
        if (query)
            r.appendf("AT+KEY=%s\r\n\r\nOK\r\n", s.keySet ? "SET" : "DEFAULT");
        else if (set && (strcmp(value, "0") == 0 || equalsNoCase(value, strlen(value), "DEFAULT")))
        {
            s.keySet = false;
            memset(s.key, 0, sizeof(s.key));
            ok(line, r);
        }
        else if (set && parseHex(value, k, kKeyBytes))
        {
            memcpy(s.key, k, kKeyBytes);
            s.keySet = true;
            // Never echo a key back: reply with the command name only.
            r.append("AT+KEY=<set>\r\n\r\nOK\r\n");
        }
        else
            error(set ? "AT+KEY=<invalid>" : line, r);
        memset(k, 0, sizeof(k));
        return true;
    }
    if (IS("PAYLOAD"))
    {
        long v;
        if (query)
            r.appendf("AT+PAYLOAD=%u\r\n\r\nOK\r\n", static_cast<unsigned>(s.payload));
        else if (set && parseLong(value, 0, 1, v))
        {
            s.payload = static_cast<PayloadMode>(v);
            ok(line, r);
        }
        else
            error(line, r);
        return true;
    }
    if (IS("STAT"))
    {
        if (query)
        {
            _host.stats(r);
            r.append("\r\nOK\r\n");
        }
        else
            error(line, r);
        return true;
    }
    // v3 commands with no meaning in v4: accepted so older hosts do not fail.
    if (IS("BAND") || IS("TYPE") || IS("BPS"))
    {
        if (query)
        {
            if (IS("BPS"))
                r.append("AT+BPS=1250\r\n\r\nOK\r\n");
            else if (IS("TYPE"))
                r.append("AT+TYPE=1\r\n\r\nOK\r\n");
            else
                r.append("AT+BAND=500 500\r\n\r\nOK\r\n");
        }
        else
            ok(line, r);
        return true;
    }
#undef IS
    if (_host.extension(line, r))
        return true;
    error(line, r); // includes AT+PAIR (reserved for v4.1)
    return true;
}

} // namespace rtklora
