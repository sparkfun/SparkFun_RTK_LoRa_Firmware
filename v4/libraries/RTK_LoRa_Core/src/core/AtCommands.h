/**
 * @file AtCommands.h
 * @brief AT command set (Protocol spec section 8.3), compatible with RTK LoRa v3 replies.
 *
 * Reply formats follow v3 exactly, because RTK Everywhere parses them:
 * - a set command echoes the line, then "\r\n\r\nOK\r\n" (or "\r\n\r\nERROR\r\n");
 * - a query replies "AT+X=value\r\n\r\nOK\r\n";
 * - `AT+V?` replies "version:4.0.0\r\n\r\nOK\r\n".
 * New settings take effect at the next `AT+TRANS`; they stay in RAM until saved.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "core/Reply.h"
#include "core/Settings.h"

namespace rtklora {

/** Collects command lines from a byte stream. CR, LF or CRLF end a line; over-long lines are dropped. */
class LineAssembler
{
  public:
    static constexpr size_t kMaxLine = 96;

    /** Add one byte. Returns true when a complete, non-empty line is ready in line(). */
    bool push(uint8_t byte);
    const char *line() const { return _line; }
    void reset();
    uint32_t overflows() const { return _overflows; }

  private:
    char _line[kMaxLine + 1] = {0};
    size_t _len = 0;
    bool _ready = false;
    bool _discard = false;
    uint32_t _overflows = 0;
};

/** Services the command processor needs from the rest of the firmware. */
class CommandHost
{
  public:
    virtual ~CommandHost() {}
    /** `AT+TRANS` accepted (reply already written): apply the settings and start the link. */
    virtual void enterDataMode() = 0;
    /** `ATI`: append board and build lines. */
    virtual void info(Reply &) {}
    /** `AT+STAT?`: append counter lines. */
    virtual void stats(Reply &) {}
    /**
     * Board or test commands not in the core set (for example the Phase 0 RF test commands in a
     * bench build). Return true if handled, with the complete reply in @p reply.
     */
    virtual bool extension(const char *, Reply &) { return false; }
};

/** Parses and executes one command line. */
class CommandProcessor
{
  public:
    CommandProcessor(SettingsManager &settings, CommandHost &host) : _settings(settings), _host(host) {}

    /**
     * Execute @p line (without its line ending). @p reply receives the complete reply.
     * @return true if the line was a recognised AT command (OK or ERROR), false if not an AT line.
     */
    bool execute(const char *line, Reply &reply);

    /** True while a legacy `AT+SAVE=1` is waiting for the next `AT+TRANS`. */
    bool saveAtTrans() const { return _saveAtTrans; }

  private:
    void ok(const char *line, Reply &reply);
    void error(const char *line, Reply &reply);
    void attributes(Reply &reply);

    SettingsManager &_settings;
    CommandHost &_host;
    bool _saveAtTrans = false;
};

/** Parse "915.000" or "915" into kHz. Returns false on malformed input or more than 3 decimals. */
bool parseMHzToKHz(const char *text, uint32_t &kHz);

} // namespace rtklora
