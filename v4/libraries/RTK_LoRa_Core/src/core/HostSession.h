/**
 * @file HostSession.h
 * @brief Command mode, data mode, escape and automatic data mode on the host port (spec 8.2 and 8.4).
 *
 * At power-up the radio is in command mode. With `AT+AUTO` > 0, if no AT command arrives within that
 * many seconds the radio starts the link with its saved settings and enters data mode; bytes that were
 * not commands (RTCM from a GNSS wired to the port) are kept, up to 2 KB, and passed to the link.
 * With `AT+AUTO` > 0, a command session left idle for 60 s also returns to data mode.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include "core/AtCommands.h"
#include "core/ByteFifo.h"
#include "core/Escape.h"

namespace rtklora {

/** The board side of a host session. */
class SessionHost : public CommandHost
{
  public:
    /** Write reply text to the host port (command port). */
    virtual void writeHost(const char *text, size_t length) = 0;
    /** Data-mode bytes from the host, for the link (a Base packs them; a Rover ignores them). */
    virtual void dataFromHost(const uint8_t *data, size_t length, uint32_t nowMs) = 0;
    /** Apply the RAM settings and start the link (Base or Rover). */
    virtual void startLink() = 0;
    /** Stop the link (escape to command mode). */
    virtual void stopLink() = 0;
};

class HostSession : private CommandHost
{
  public:
    static constexpr uint32_t kIdleReturnMs = 60000;
    static constexpr size_t kWindowBuffer = 2048;

    enum class Mode : uint8_t
    {
        Command,
        Data
    };

    HostSession(SettingsManager &settings, SessionHost &host);

    /** Power-up: command mode, with the automatic data-mode window if `AT+AUTO` > 0. */
    void begin(uint32_t nowMs);

    /** Bytes from the command port (on Torch, NUCLEO and LoRaSerial also the data port). */
    void feed(const uint8_t *data, size_t length, uint32_t nowMs);

    /**
     * Bytes from a separate data port (Facet FP with `AT+DPRT=0`: the GNSS on UART1). Passed to the
     * link in data mode, kept during the automatic data-mode window, otherwise dropped.
     */
    void feedDataPort(const uint8_t *data, size_t length, uint32_t nowMs);

    /**
     * Whether the command port also carries data (true by default). When it does not, "+++" on the
     * command port escapes at once, because nothing else arrives there in data mode.
     */
    void setSharedPort(bool shared) { _sharedPort = shared; }

    /** Call often (every few ms): timers for the window, idle return and escape guard. */
    void tick(uint32_t nowMs);

    Mode mode() const { return _mode; }
    bool windowOpen() const { return _windowOpen; }
    const CommandProcessor &commands() const { return _commands; }

  private:
    // CommandHost (from the processor) -> forwarded to the board.
    void enterDataMode() override;
    void info(Reply &r) override { _host.info(r); }
    void stats(Reply &r) override { _host.stats(r); }
    bool extension(const char *line, Reply &r) override { return _host.extension(line, r); }

    void commandByte(uint8_t byte, uint32_t nowMs);
    void enterData(uint32_t nowMs);
    void enterCommand();

    SettingsManager &_settings;
    SessionHost &_host;
    CommandProcessor _commands;
    LineAssembler _lines;
    EscapeDetector _escape;
    Reply _reply;
    ByteFifo<kWindowBuffer> _windowBytes;
    Mode _mode = Mode::Command;
    bool _sharedPort = true;
    bool _swallowLf = false; ///< Drop the LF of the CRLF that ended AT+TRANS.
    bool _windowOpen = false;
    uint32_t _windowEndMs = 0;
    uint32_t _lastInputMs = 0;
    uint32_t _nowMs = 0;
};

} // namespace rtklora
