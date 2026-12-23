#include "core/HostSession.h"

namespace rtklora {

constexpr uint32_t HostSession::kIdleReturnMs;
constexpr size_t HostSession::kWindowBuffer;

HostSession::HostSession(SettingsManager &settings, SessionHost &host)
    : _settings(settings), _host(host), _commands(settings, *this)
{
}

void HostSession::begin(uint32_t nowMs)
{
    _nowMs = nowMs;
    _mode = Mode::Command;
    _lines.reset();
    _windowBytes.clear();
    _lastInputMs = nowMs;
    const uint8_t seconds = _settings.current().autoSeconds;
    _windowOpen = seconds > 0;
    _windowEndMs = nowMs + 1000u * seconds;
}

void HostSession::enterDataMode()
{
    // AT+TRANS: the reply has been queued by the processor; it is written before the link starts.
    enterData(_nowMs);
    _swallowLf = true;
}

void HostSession::enterData(uint32_t nowMs)
{
    if (_reply.length())
    {
        _host.writeHost(_reply.text(), _reply.length());
        _reply.clear();
    }
    _mode = Mode::Data;
    _swallowLf = false;
    _windowOpen = false;
    _lines.reset();
    _host.startLink(); // may call setSharedPort() for the settings now in force
    _escape.begin(nowMs, _sharedPort && _settings.current().role == Role::Base);
    if (!_windowBytes.empty())
    {
        uint8_t chunk[64];
        size_t n;
        while ((n = _windowBytes.read(chunk, sizeof(chunk))) > 0)
            _host.dataFromHost(chunk, n, nowMs);
    }
}

void HostSession::enterCommand()
{
    _host.stopLink();
    _mode = Mode::Command;
    _lines.reset();
    _lastInputMs = _nowMs;
    static const char ok[] = "\r\nOK\r\n";
    _host.writeHost(ok, sizeof(ok) - 1);
}

void HostSession::commandByte(uint8_t byte, uint32_t nowMs)
{
    if (_windowOpen)
        _windowBytes.put(byte);
    if (!_lines.push(byte))
        return;
    _reply.clear();
    const bool isCommand = _commands.execute(_lines.line(), _reply);
    if (isCommand)
    {
        _windowOpen = false; // a real command cancels automatic data mode
        _windowBytes.clear();
    }
    if (_reply.length())
    {
        _host.writeHost(_reply.text(), _reply.length());
        _reply.clear();
    }
    (void)nowMs;
}

void HostSession::feed(const uint8_t *data, size_t length, uint32_t nowMs)
{
    _nowMs = nowMs;
    for (size_t i = 0; i < length; ++i)
    {
        if (_mode == Mode::Command)
        {
            _lastInputMs = nowMs;
            commandByte(data[i], nowMs);
            continue;
        }
        if (_swallowLf)
        {
            _swallowLf = false;
            if (data[i] == '\n')
                continue;
        }
        uint8_t out[6];
        size_t n = 0;
        const EscapeDetector::Event e = _escape.push(data[i], nowMs, out, n);
        if (e == EscapeDetector::Event::None)
        {
            if (n)
                _host.dataFromHost(out, n, nowMs);
            continue;
        }
        enterCommand();
        if (e == EscapeDetector::Event::EscapeAndByte)
            commandByte(out[0], nowMs);
    }
}

void HostSession::feedDataPort(const uint8_t *data, size_t length, uint32_t nowMs)
{
    _nowMs = nowMs;
    if (_mode == Mode::Data)
        _host.dataFromHost(data, length, nowMs);
    else if (_windowOpen)
        _windowBytes.write(data, length);
}

void HostSession::tick(uint32_t nowMs)
{
    _nowMs = nowMs;
    if (_mode == Mode::Data)
    {
        if (_escape.tick(nowMs) == EscapeDetector::Event::Escape)
            enterCommand();
        return;
    }
    if (_windowOpen && static_cast<int32_t>(nowMs - _windowEndMs) >= 0)
    {
        enterData(nowMs);
        return;
    }
    if (!_windowOpen && _settings.current().autoSeconds > 0 && nowMs - _lastInputMs >= kIdleReturnMs)
        enterData(nowMs);
}

} // namespace rtklora
