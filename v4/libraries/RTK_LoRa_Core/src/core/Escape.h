/**
 * @file Escape.h
 * @brief Data-mode escape to command mode (Protocol spec section 8.2).
 *
 * Base (its data port carries RTCM to send): the guard-time form only. At least 1 s of silence, then
 * "+++", then either 1 s of silence or (after an optional CR/LF) the start of an "AT" command. The second
 * case keeps today's RTK Everywhere working: it sends "+++\r\n", waits 100 ms and sends "AT+V?\r\n".
 * "+++" inside a data stream is data, so RTCM containing "+++" no longer drops the radio out of data mode.
 *
 * Rover (its data port input is otherwise unused): "+++" anywhere escapes at once, as in v3.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace rtklora {

class EscapeDetector
{
  public:
    static constexpr uint32_t kGuardMs = 1000;

    enum class Event : uint8_t
    {
        None,          ///< Nothing to report; pass out[] (if any) as data.
        Escape,        ///< Escape complete; switch to command mode. out[] is empty.
        EscapeAndByte  ///< Escape complete; switch to command mode and feed out[0] to the command parser.
    };

    /** Start of a data-mode session at @p nowMs, for a Base (strict) or Rover (lenient). */
    void begin(uint32_t nowMs, bool strict);

    /**
     * @brief Offer one data-mode byte.
     * @param out    Receives up to 6 bytes to pass on as data (held bytes released), or the byte to feed
     *               to the command parser for EscapeAndByte.
     * @param outLen Number of bytes in @p out.
     */
    Event push(uint8_t byte, uint32_t nowMs, uint8_t out[6], size_t &outLen);

    /** Call regularly; completes a guard-time escape after the trailing silence. */
    Event tick(uint32_t nowMs);

    /** True while bytes are held (a possible escape in progress). */
    bool holding() const { return _held > 0; }

  private:
    void release(uint8_t out[6], size_t &outLen);
    bool _strict = true;
    uint32_t _lastByteMs = 0;
    uint8_t _plus = 0;   ///< '+' characters held.
    uint8_t _crlf = 0;   ///< CR/LF characters held after "+++".
    uint8_t _held = 0;
    uint8_t _heldBytes[5] = {};
    uint8_t _loosePlus = 0; ///< Rover: consecutive '+' seen.
};

} // namespace rtklora
