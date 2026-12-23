/**
 * @file Firmware.cpp
 * @brief RTK LoRa v4 board firmware: ports, host session, link and reports (Phases 2 and 3).
 *
 * Host ports, 115200 8N1:
 * - Torch / Facet FP: UART2 (PA2/PA3) carries commands, and data when AT+DPRT=1. UART1 (PA9/PA10)
 *   carries data when AT+DPRT=0 (Facet FP: the GNSS).
 * - NUCLEO-WL55JC1: the ST-LINK virtual COM port carries commands and data.
 * - LoRaSerial: USB and Serial1, both carrying commands and data. Output goes to both. Input is taken from
 *   one port at a time (PortArbiter: the port that sent last owns the input until it is silent for 500 ms),
 *   so two streams are never mixed. RTS (PA13) is held low (ready); CTS is ignored (no flow control).
 *   Serial1 runs at AT+SERIALSPEED (factory 115200); USB ignores the baud rate.
 *
 * Nothing is printed unsolicited in normal operation, because the command port can be the data port.
 * Bench test mode (AT+TEST=1) prints status lines in the Phase 0 format for the test tools.
 */

#include <Arduino.h>
#include "BoardConfig.h"
#include "LinkEngine.h"
#include "RadioLink.h"
#include "Storage.h"
#include "LoRaSerialUi.h"

#if defined(RTK_RADIO_STM32WL)
#include "stm32wlxx_hal.h"
#endif

using namespace rtklora;

static const char *kFirmwareTag = "phase3-0.4.1";

// ------------------------------------------------------------------------------------------ ports

#if defined(RTK_RADIO_STM32WL)
static Uart portA(RTK_UART_A_RX, RTK_UART_A_TX);
#if defined(RTK_UART_B_RX)
static Uart portB(RTK_UART_B_RX, RTK_UART_B_TX);
#define RTK_HAVE_PORT_B 1
#endif
#endif

namespace {

void portsBegin()
{
#if defined(RTK_RADIO_STM32WL)
    portA.begin(115200);
#if defined(RTK_HAVE_PORT_B)
    portB.begin(115200);
#endif
#else
    SerialUSB.begin(115200);
    Serial1.begin(115200);
    pinMode(RTK_PIN_RTS, OUTPUT);
    digitalWrite(RTK_PIN_RTS, LOW); // ready: the host may always send (SAMD21 RTS is active low)
    pinMode(RTK_PIN_CTS, INPUT_PULLUP);
#endif
}

#if defined(RTK_RADIO_SX1276)
/**
 * USB output only while a program on the PC has the port open (DTR set). Otherwise each write would wait
 * for the USB timeout. A write blocks for a few ms while the PC collects it; the Rover only writes in the
 * quiet part of a slot (RTK_DEFER_CRYPTO), when no packet is being streamed through the radio FIFO.
 */
void usbWrite(const uint8_t *d, size_t n)
{
    if (SerialUSB.dtr())
        SerialUSB.write(d, n);
}
#endif

/** Write to a port without blocking the radio loop; returns the bytes accepted. */
size_t writeNonBlocking(Stream &s, const uint8_t *d, size_t n)
{
    const int room = s.availableForWrite();
    if (room <= 0)
        return 0;
    const size_t k = n < static_cast<size_t>(room) ? n : static_cast<size_t>(room);
    return s.write(d, k);
}

} // namespace

/** Rover output to the data port (dropped, and counted, if the port cannot take it). */
class DataPortSink : public ByteSink
{
  public:
    bool useB = false;
    uint32_t dropped = 0;
    uint32_t activityMs = 0;
    void write(const uint8_t *d, size_t n) override
    {
#if defined(RTK_RADIO_STM32WL)
#if defined(RTK_HAVE_PORT_B)
        Stream &s = useB ? static_cast<Stream &>(portB) : static_cast<Stream &>(portA);
#else
        Stream &s = portA;
#endif
        const size_t k = writeNonBlocking(s, d, n);
        dropped += static_cast<uint32_t>(n - k);
#else
        usbWrite(d, n);
        dropped += static_cast<uint32_t>(n - writeNonBlocking(Serial1, d, n));
#if defined(RTK_HAS_LORASERIAL_UI)
        activityMs = millis();
#endif
#endif
    }
};

// ------------------------------------------------------------------------------------------ objects

static FlashSettings settingsStorage;
static FlashEpoch epochStorage;
static SettingsManager settings(boardProfile(), settingsStorage);
static EpochStore epochs(epochStorage);
static RadioLink radio;
static DataPortSink dataSink;
static LinkEngine link(radio, dataSink);

static bool testMode = false;  ///< AT+TEST (RAM only)
static bool cryptoOn = true;   ///< AT+CRYPTO (test mode only, RAM only)
static bool noWait = false;    ///< AT+NOWAIT (test mode only: 1 s start-up silence)
static bool clockLocked = false;
static bool settingsLoaded = false;
static bool linkStartFailed = false;
static uint32_t serial1Speed = 115200; ///< LoRaSerial: Serial1 baud now in use
static bool bandOk = true;          ///< LoRaSerial: board ID says 915 MHz (or unknown); false = radio disabled
static float boardIdVolts = 0;
static const char *boardBand = "n/a";
#if defined(RTK_RADIO_SX1276)
static PortArbiter arbiter;
#endif
#if defined(RTK_HAS_LORASERIAL_UI)
static LoRaSerialUi ui;
#endif

static uint64_t now64()
{
    static uint32_t last = 0;
    static uint64_t high = 0;
    const uint32_t t = micros();
    if (t < last)
        high += (1ULL << 32);
    last = t;
    return high | t;
}

// ------------------------------------------------------------------------------------------ host

class Host : public SessionHost, public LinkEvents
{
  public:
    void writeHost(const char *text, size_t length) override
    {
#if defined(RTK_RADIO_STM32WL)
        portA.write(reinterpret_cast<const uint8_t *>(text), length);
#else
        usbWrite(reinterpret_cast<const uint8_t *>(text), length);
        Serial1.write(reinterpret_cast<const uint8_t *>(text), length);
#endif
    }

    void dataFromHost(const uint8_t *data, size_t length, uint32_t nowMs) override
    {
        link.hostData(data, length, nowMs);
    }

    void startLink() override;
    void stopLink() override { link.stop(); }
    void enterDataMode() override {} // not used: HostSession handles AT+TRANS
    void info(Reply &r) override;
    void stats(Reply &r) override;
    bool extension(const char *line, Reply &r) override;

    void event(const char *line) override
    {
        writeHost(line, strlen(line));
        writeHost("\r\n", 2);
    }
};

static Host host;
static HostSession session(settings, host);

void Host::startLink()
{
    const Settings &s = settings.current();
    const bool shared = !RTK_HAS_DPRT || s.dataPort == 1;
    session.setSharedPort(shared);
    dataSink.useB = !shared;
    if (!bandOk)
    {
        linkStartFailed = true;
        if (testMode)
            event("ERROR radio disabled: this board is not the 915 MHz variant");
        return;
    }
    radio.setPower(settings.clampPower(s.power));
    const uint64_t epoch = s.role == Role::Base ? epochs.next() : 0;
    const uint32_t quiet = (testMode && noWait) ? 1000u : kBaseQuietMs;
    linkStartFailed = !link.start(s, epoch, testMode, cryptoOn, quiet, now64());
    if (testMode)
    {
        if (linkStartFailed)
            event("ERROR link not started (radio or epoch store)");
        else if (s.role == Role::Base)
            event(noWait ? "Base starts in 1 s (RF silent until then)" : "Base starts in 20 s (RF silent until then)");
        else
            event("Rover acquiring on channel 36 (920.250 MHz)");
    }
}

void Host::info(Reply &r)
{
    const Settings &s = settings.current();
    r.appendf("RTK LoRa %s %s\r\n", kVersionString, kFirmwareTag);
    r.appendf("Board: %s\r\n", RTK_BOARD_NAME);
#if defined(RTK_RADIO_STM32WL)
    r.appendf("Clock: %lu MHz, MSI locked to LSE: %s\r\n", static_cast<unsigned long>(F_CPU / 1000000),
              clockLocked ? "yes" : "NO (timing may drift)");
#else
    const bool closedLoop = SYSCTRL->DFLLCTRL.bit.MODE && SYSCTRL->PCLKSR.bit.XOSC32KRDY;
    r.appendf("Clock: %lu MHz, DFLL locked to the 32.768 kHz crystal: %s\r\n", static_cast<unsigned long>(F_CPU / 1000000),
              closedLoop ? "yes" : "NO (timing may drift)");
    r.appendf("Board ID: %d.%02d V (%s)%s\r\n", static_cast<int>(boardIdVolts),
              static_cast<int>(boardIdVolts * 100) % 100, boardBand, bandOk ? "" : ": RADIO DISABLED");
    const uint32_t end = storageImageEnd(), row = storageFirstRow();
    r.appendf("Flash store: 0x%05lX-0x3FFFF, image ends 0x%05lX (%s)\r\n", static_cast<unsigned long>(row),
              static_cast<unsigned long>(end), end <= row ? "OK" : "OVERLAP: nothing can be saved");
#endif
    r.appendf("Radio init: %d\r\n", radio.initCode());
    r.appendf("Radio oscillator: %s\r\n", radio.usingTcxo() ? "TCXO" : "crystal (XTAL)");
    if (RTK_RSSI_HIGH_DB)
        r.appendf("Reported RSSI reads about %d dB above the level at the RF connector (front-end gain)\r\n",
                  RTK_RSSI_HIGH_DB);
#if defined(RTK_RADIO_STM32WL)
    if (!link.running() && radio.ok())
    {
        radio.standby();
        r.appendf("Crystal trim XTA=0x%X XTB=0x%X\r\n", radio.trimXta(), radio.trimXtb());
    }
#endif
    r.appendf("PWR=%d dBm drive (min %d, max %d in this image)  NET=%04X  KEY=%s  PAYLOAD=%u  AUTO=%u\r\n", s.power,
              boardProfile().minPower, boardProfile().maxPower, s.effectiveNetwork(), s.keySet ? "set" : "default",
              static_cast<unsigned>(s.payload), s.autoSeconds);
    r.appendf("Settings: %s\r\n", settingsLoaded ? "loaded from flash" : "defaults (nothing valid in flash)");
#if defined(RTK_RADIO_SX1276)
    r.appendf("Serial1 (header): %lu baud (AT+SERIALSPEED); USB: any\r\n", static_cast<unsigned long>(serial1Speed));
#endif
    r.appendf("TEST=%u CRYPTO=%u NOWAIT=%u RXSTART=%lu DIAG=%u\r\n", testMode, cryptoOn, noWait,
              static_cast<unsigned long>(link.rxStartUs()), static_cast<unsigned>(settings.current().diagSeconds));

    // Self-test and timing of one seal and one open of a full packet.
    GcmAead gcm;
    uint8_t key[kKeyBytes];
    s.effectiveKey(key);
    frame::Cell cell;
    uint8_t data[frame::kCellDataBytes];
    for (size_t i = 0; i < sizeof(data); ++i)
        data[i] = static_cast<uint8_t>(i);
    frame::makeDataCell(data, sizeof(data), 0, cell);
    frame::Header h{s.effectiveNetwork(), 1, 0, frame::Position::Data0};
    uint8_t packet[frame::kPacketBytes];
    uint32_t t = micros();
    frame::seal(h, cell, key, gcm, packet);
    const uint32_t sealUs = micros() - t;
    frame::Header hh;
    frame::Cell cc;
    t = micros();
    const bool ok = frame::open(packet, sizeof(packet), s.effectiveNetwork(), key, gcm, hh, cc) &&
                    memcmp(cc.bytes, cell.bytes, frame::kCellBytes) == 0;
    const uint32_t openUs = micros() - t;
    r.appendf("AES-128-GCM seal %lu us, open %lu us (self-test %s)\r\n", static_cast<unsigned long>(sealUs),
              static_cast<unsigned long>(openUs), ok ? "OK" : "FAILED");
}

void Host::stats(Reply &r)
{
    const LinkStats &st = link.stats();
    if (link.role() == Role::Base)
    {
        r.appendf("BASE slots=%lu sent=%lu late=%lu overrun=%lu budgetRefused=%lu sealMax=%luus\r\n",
                  static_cast<unsigned long>(st.slots), static_cast<unsigned long>(st.sent),
                  static_cast<unsigned long>(st.late), static_cast<unsigned long>(st.overruns),
                  static_cast<unsigned long>(st.budgetRefused), static_cast<unsigned long>(st.sealMaxUs));
        uint32_t mn = 0xFFFFFFFFu, mx = 0;
        for (uint8_t c = 0; c < kChannels; ++c)
        {
            if (st.channelUse[c] < mn)
                mn = st.channelUse[c];
            if (st.channelUse[c] > mx)
                mx = st.channelUse[c];
        }
        r.appendf("Channel use: min %lu max %lu\r\n", static_cast<unsigned long>(mn), static_cast<unsigned long>(mx));
        auto mean = [&](uint8_t p) {
            return static_cast<unsigned long>(st.launchCount[p] ? st.launchLateSumUs[p] / st.launchCount[p] : 0);
        };
        r.appendf("Launch late (us) D0/D1/P: mean %lu/%lu/%lu max %lu/%lu/%lu\r\n", mean(0), mean(1), mean(2),
                  static_cast<unsigned long>(st.launchLateMaxUs[0]), static_cast<unsigned long>(st.launchLateMaxUs[1]),
                  static_cast<unsigned long>(st.launchLateMaxUs[2]));
        const CellPacker::Counters &p = link.packer().counters();
        r.appendf("Packer: frames=%lu aged=%lu overflow=%lu ignored=%lu bytes=%lu pending=%u\r\n",
                  static_cast<unsigned long>(p.framesQueued), static_cast<unsigned long>(p.framesAged),
                  static_cast<unsigned long>(p.framesOverflow), static_cast<unsigned long>(p.bytesIgnored),
                  static_cast<unsigned long>(p.bytesSent), static_cast<unsigned>(link.packer().pending()));
    }
    else
    {
        const int tenths = static_cast<int>(st.lastRssi * 10.0f - 0.5f);
        r.appendf("ROVER %s slots=%lu rx=%lu authFail=%lu cells=%lu/%lu bitErr=%lu/%lu pkts(D0/D1/P)=%lu/%lu/%lu "
                  "parityRec=%lu locks=%lu losses=%lu RSSI=%d.%d\r\n",
                  link.roverLocked() ? "LOCKED" : "ACQUIRING", static_cast<unsigned long>(st.slots),
                  static_cast<unsigned long>(st.rx), static_cast<unsigned long>(st.authFail),
                  static_cast<unsigned long>(st.cellsOk), static_cast<unsigned long>(st.cellsExpected),
                  static_cast<unsigned long>(st.bitErrors), static_cast<unsigned long>(st.bitsCompared),
                  static_cast<unsigned long>(st.rxByPos[0]), static_cast<unsigned long>(st.rxByPos[1]),
                  static_cast<unsigned long>(st.rxByPos[2]), static_cast<unsigned long>(st.parityRecoveries),
                  static_cast<unsigned long>(st.locks), static_cast<unsigned long>(st.losses), tenths / 10,
                  abs(tenths % 10));
        {
            const RoverTracker &tr = link.tracker();
            const RoverTracker::Counters &tc = tr.counters();
            uint8_t plan[8];
            const uint8_t n = tr.acquisitionPlan(plan, sizeof(plan));
            char p[40] = {0};
            size_t len = 0;
            for (uint8_t i = 0; i < n && len + 4 < sizeof(p); ++i)
                len += snprintf(p + len, sizeof(p) - len, i ? ",%u" : "%u", static_cast<unsigned>(plan[i]));
            r.appendf("Acquire: last %lu.%lu s on ch %u, max %lu.%lu s, false starts %lu; plan %s\r\n",
                      static_cast<unsigned long>(tc.lastAcquireMs / 1000), static_cast<unsigned long>(tc.lastAcquireMs % 1000 / 100),
                      static_cast<unsigned>(tc.lastAcquireChannel), static_cast<unsigned long>(tc.maxAcquireMs / 1000),
                      static_cast<unsigned long>(tc.maxAcquireMs % 1000 / 100), static_cast<unsigned long>(tc.falseStarts), p);
        }
        if (st.listenCount)
            r.appendf("Listen start (us into the slot; D0 at 10000): min %lu mean %lu max %lu n=%lu\r\n",
                      static_cast<unsigned long>(st.listenMinUs),
                      static_cast<unsigned long>(st.listenSumUs / st.listenCount),
                      static_cast<unsigned long>(st.listenMaxUs), static_cast<unsigned long>(st.listenCount));
        const StreamAssembler::Counters &a = link.assembler().counters();
        r.appendf("Output: frames=%lu bytes=%lu gaps=%lu dropped=%lu\r\n", static_cast<unsigned long>(a.framesOut),
                  static_cast<unsigned long>(a.bytesOut), static_cast<unsigned long>(a.gaps),
                  static_cast<unsigned long>(dataSink.dropped));
    }
}

bool Host::extension(const char *line, Reply &r)
{
    auto is = [&](const char *cmd) { return strcasecmp(line, cmd) == 0; };
    auto flag = [&](const char *name, bool &v) -> bool {
        const size_t n = strlen(name);
        if (strncasecmp(line, name, n) != 0)
            return false;
        const char *rest = line + n;
        if (!strcmp(rest, "?"))
            r.appendf("%s=%u\r\n\r\nOK\r\n", name, v ? 1u : 0u);
        else if (!strcmp(rest, "=0") || !strcmp(rest, "=1"))
        {
            v = rest[1] == '1';
            r.appendf("%s\r\n\r\nOK\r\n", line);
        }
        else
            r.appendf("%s\r\n\r\nERROR\r\n", line);
        return true;
    };
    if (is("ATZ"))
    {
        r.append("ATZ\r\n\r\nOK\r\n");
        writeHost(r.text(), r.length());
        delay(50);
        NVIC_SystemReset();
        return true;
    }
    // Bench test controls: RAM only, never saved, so a product unit always boots with them off.
    if (flag("AT+TEST", testMode))
        return true;
    if (!strncasecmp(line, "AT+CRYPTO", 9))
    {
        if (!testMode && !strcmp(line + 9, "=0"))
        {
            r.appendf("%s\r\n\r\nERROR\r\n", line); // clear-text frames only in bench test mode
            return true;
        }
        return flag("AT+CRYPTO", cryptoOn);
    }
    if (!strncasecmp(line, "AT+RXSTART", 10))
    {
        // Rover bench control, RAM only: start the receiver this many us into each slot (0 = right after the hop).
        const char *rest = line + 10;
        if (!strcmp(rest, "?"))
            r.appendf("AT+RXSTART=%lu\r\n\r\nOK\r\n", static_cast<unsigned long>(link.rxStartUs()));
        else if (rest[0] == '=' && rest[1])
        {
            char *end = nullptr;
            const unsigned long v = strtoul(rest + 1, &end, 10);
            if (*end || v > 9500)
                r.appendf("%s\r\n\r\nERROR\r\n", line);
            else
            {
                link.setRxStartUs(static_cast<uint32_t>(v));
                r.appendf("%s\r\n\r\nOK\r\n", line);
            }
        }
        else
            r.appendf("%s\r\n\r\nERROR\r\n", line);
        return true;
    }
    if (!strncasecmp(line, "AT+DIAG", 7))
    {
        // Saved with AT+SAVE: a $PRTKD status sentence on the data port every n s in data mode (0 = off).
        // For hosts that only show the data port, such as RTK Everywhere's LoRa RX / TX tests.
        const char *rest = line + 7;
        if (!strcmp(rest, "?"))
            r.appendf("AT+DIAG=%u\r\n\r\nOK\r\n", static_cast<unsigned>(settings.current().diagSeconds));
        else if (rest[0] == '=' && rest[1])
        {
            char *end = nullptr;
            const unsigned long v = strtoul(rest + 1, &end, 10);
            if (*end || v > record::kMaxDiagSeconds)
                r.appendf("%s\r\n\r\nERROR\r\n", line);
            else
            {
                settings.current().diagSeconds = static_cast<uint8_t>(v);
                r.appendf("%s\r\n\r\nOK\r\n", line);
            }
        }
        else
            r.appendf("%s\r\n\r\nERROR\r\n", line);
        return true;
    }
    if (!strncasecmp(line, "AT+NOWAIT", 9))
    {
        if (!testMode && !strcmp(line + 9, "=1"))
        {
            r.appendf("%s\r\n\r\nERROR\r\n", line); // the 20 s start-up silence is shortened only in test mode
            return true;
        }
        return flag("AT+NOWAIT", noWait);
    }
    return false;
}

// ------------------------------------------------------------------------------------------ diagnostics

/**
 * AT+DIAG: one NMEA-style status sentence on the data port, e.g.
 *   $PRTKD,R,ACQ,clk=1,up=63,ch=36,rx=0,bad=0,auth=0,rej=0,cand=0,fs=0,err=0,locks=0,loss=0,cells=0/0,out=0,drop=0,rssi=0*hh
 *   $PRTKD,B,RUN,clk=1,up=63,slots=420,sent=1260,late=0,frames=210,ignored=0*hh
 * clk: MSI locked to the 32.768 kHz crystal (STM32WL; always 1 on LoRaSerial). err: timing error (us) of the
 * Rover's last lock confirmation; beyond +/-2000 the lock is refused.
 */
static void sendDiag(uint64_t now)
{
    char s[200];
    int n;
    const LinkStats &st = link.stats();
#if defined(RTK_RADIO_STM32WL)
    const unsigned clk = clockLocked ? 1u : 0u;
#else
    const unsigned clk = 1u;
#endif
    const unsigned long up = static_cast<unsigned long>(now / 1000000ULL);
    if (link.role() == Role::Base)
    {
        const CellPacker::Counters &p = link.packer().counters();
        n = snprintf(s, sizeof(s), "$PRTKD,B,%s,clk=%u,up=%lu,slots=%lu,sent=%lu,late=%lu,frames=%lu,ignored=%lu",
                     link.baseWaiting(now) ? "WAIT" : "RUN", clk, up, static_cast<unsigned long>(st.slots),
                     static_cast<unsigned long>(st.sent), static_cast<unsigned long>(st.late),
                     static_cast<unsigned long>(p.framesQueued), static_cast<unsigned long>(p.bytesIgnored));
    }
    else
    {
        const RoverTracker &tr = link.tracker();
        const RoverTracker::Counters &tc = tr.counters();
        const char *state = tr.state() == RoverTracker::State::Locked
                                ? "LCK"
                                : (tr.state() == RoverTracker::State::Provisional ? "PRO" : "ACQ");
        const int tenths = static_cast<int>(st.lastRssi * 10.0f - 0.5f);
        n = snprintf(s, sizeof(s),
                     "$PRTKD,R,%s,clk=%u,up=%lu,ch=%u,rx=%lu,bad=%lu,auth=%lu,rej=%lu,cand=%lu,fs=%lu,err=%ld,"
                     "locks=%lu,loss=%lu,cells=%lu/%lu,out=%lu,drop=%lu,rssi=%d.%d",
                     state, clk, up, static_cast<unsigned>(link.listenChannel()), static_cast<unsigned long>(st.rx),
                     static_cast<unsigned long>(st.rxBad), static_cast<unsigned long>(st.authFail),
                     static_cast<unsigned long>(tc.rejected), static_cast<unsigned long>(tc.candidates),
                     static_cast<unsigned long>(tc.falseStarts), static_cast<long>(tc.lastConfirmErrUs),
                     static_cast<unsigned long>(tc.locks), static_cast<unsigned long>(tc.losses),
                     static_cast<unsigned long>(st.cellsOk), static_cast<unsigned long>(st.cellsExpected),
                     static_cast<unsigned long>(link.assembler().counters().framesOut),
                     static_cast<unsigned long>(dataSink.dropped), tenths / 10, abs(tenths % 10));
    }
    if (n <= 0 || n > static_cast<int>(sizeof(s)) - 6)
        return;
    uint8_t x = 0;
    for (int i = 1; i < n; ++i)
        x ^= static_cast<uint8_t>(s[i]);
    n += snprintf(s + n, sizeof(s) - n, "*%02X\r\n", x);
    dataSink.write(reinterpret_cast<const uint8_t *>(s), static_cast<size_t>(n));
}

// ------------------------------------------------------------------------------------------ entropy

/**
 * 64 random bits for a fresh epoch start (no valid limit stored: new board, reflash, power cut).
 * AES-128 under a key of 16 radio noise bytes (RSSI LSBs, about 160 ms) over the chip's unique ID and the
 * time since reset in microseconds. Only needed on the first Base start after the store was lost.
 */
uint64_t rtkEntropy64()
{
    uint8_t key[kKeyBytes];
    for (size_t i = 0; i < sizeof(key); ++i)
        key[i] = radio.noiseByte() ^ static_cast<uint8_t>(micros());
    uint32_t words[4];
#if defined(RTK_RADIO_STM32WL)
    words[0] = HAL_GetUIDw0();
    words[1] = HAL_GetUIDw1();
    words[2] = HAL_GetUIDw2();
#else
    words[0] = *reinterpret_cast<const volatile uint32_t *>(0x0080A00C);
    words[1] = *reinterpret_cast<const volatile uint32_t *>(0x0080A040) ^
               *reinterpret_cast<const volatile uint32_t *>(0x0080A044);
    words[2] = *reinterpret_cast<const volatile uint32_t *>(0x0080A048);
#endif
    words[3] = micros();
    uint8_t in[16], out[16];
    memcpy(in, words, sizeof(in));
    aes128EncryptBlock(key, in, out);
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
        v = (v << 8) | out[i];
    return v ? v : 1;
}

// ------------------------------------------------------------------------------------------ board ID

#if defined(RTK_PIN_BOARD_ID)
/** LoRaSerial: read the band divider (as the original firmware). A 433 or 868 MHz board never transmits here. */
static void checkBoardId()
{
    int sum = 0;
    for (int i = 0; i < 8; ++i)
        sum += analogRead(RTK_PIN_BOARD_ID);
    boardIdVolts = 3.3f * (sum / 8) / 1024.0f;
    // +/-10 %: the three values are far apart (1.64 / 2.20 / 2.48 V), and LoRaSerial 1 reads 1.64-1.69 V.
    auto near = [](float v, float target) { return v > target * 0.90f && v < target * 1.10f; };
    if (near(boardIdVolts, 1.64f))
        boardBand = "915 MHz";
    else if (near(boardIdVolts, 2.20f))
    {
        boardBand = "433 MHz";
        bandOk = false;
    }
    else if (near(boardIdVolts, 2.48f))
    {
        boardBand = "868 MHz";
        bandOk = false;
    }
    else
        boardBand = "unknown divider: assumed 915 MHz";
}
#endif

// ------------------------------------------------------------------------------------------ clock

#if defined(RTK_RADIO_STM32WL)
/** Start the 32.768 kHz crystal without waiting (RTK Everywhere sends AT+V? 50 ms after a reset). */
static void startLse()
{
    HAL_PWR_EnableBkUpAccess();
    __HAL_RCC_LSEDRIVE_CONFIG(RCC_LSEDRIVE_LOW);
    __HAL_RCC_LSE_CONFIG(RCC_LSE_ON);
}

/** Once the LSE runs, lock the 48 MHz MSI to it (otherwise the MSI is only good to about 1 %). */
static void serviceClockLock()
{
    if (!clockLocked && __HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY))
    {
        HAL_RCCEx_EnableMSIPLLMode();
        clockLocked = true;
    }
}
#endif

// ------------------------------------------------------------------------------------------ serial speed

#if defined(RTK_RADIO_SX1276)
/**
 * Apply AT+SERIALSPEED to Serial1 once the setting differs from the speed in use (after AT+SERIALSPEED=,
 * AT+DEFAULT, or at power-up). The command's reply has already been queued at the old speed: flush() waits
 * for it to leave, then the UART restarts at the new speed.
 */
static void serviceSerialSpeed()
{
    const uint32_t want = settings.current().serialSpeed;
    if (want == 0 || want == serial1Speed)
        return;
    Serial1.flush();
    Serial1.end();
    Serial1.begin(want);
    serial1Speed = want;
}
#endif

// ------------------------------------------------------------------------------------------ entry points

void setup()
{
    pinMode(RTK_STATUS_PIN, OUTPUT);
    digitalWrite(RTK_STATUS_PIN, LOW);
    portsBegin();
#if defined(RTK_HAS_LORASERIAL_UI)
    ui.begin();
#endif
#if defined(RTK_PIN_BOARD_ID)
    checkBoardId();
#endif
#if defined(RTK_RADIO_STM32WL)
    startLse();
#endif
    randomSeed(micros());
    settingsLoaded = settings.load();
    settings.current().power = settings.clampPower(settings.current().power);
    if (bandOk)
        radio.begin(settings.current().power);
    link.setEvents(&host);
    const Settings &s = settings.current();
    session.setSharedPort(!RTK_HAS_DPRT || s.dataPort == 1);
    session.begin(millis());
#if defined(RTK_RADIO_SX1276)
    serviceSerialSpeed();
#endif
}

void loop()
{
    const uint32_t ms = millis();
    uint8_t buf[64];
    size_t n = 0;
#if defined(RTK_RADIO_STM32WL)
    serviceClockLock();
    while (n < sizeof(buf) && portA.available())
        buf[n++] = static_cast<uint8_t>(portA.read());
    if (n)
        session.feed(buf, n, ms);
#if defined(RTK_HAVE_PORT_B)
    n = 0;
    while (n < sizeof(buf) && portB.available())
        buf[n++] = static_cast<uint8_t>(portB.read());
    if (n)
    {
        // UART1 carries data only when AT+DPRT=0; otherwise its input is ignored.
        if (RTK_HAS_DPRT && settings.current().dataPort == 0)
            session.feedDataPort(buf, n, ms);
    }
#endif
#else
    // One port at a time: bytes from the port that does not own the input are read and dropped.
    while (n < sizeof(buf) && SerialUSB.available())
        buf[n++] = static_cast<uint8_t>(SerialUSB.read());
    if (n && arbiter.accept(0, n, ms))
        session.feed(buf, n, ms);
    const bool usbIn = n > 0;
    n = 0;
    while (n < sizeof(buf) && Serial1.available())
        buf[n++] = static_cast<uint8_t>(Serial1.read());
    if (n && arbiter.accept(1, n, ms))
        session.feed(buf, n, ms);
#if defined(RTK_HAS_LORASERIAL_UI)
    if (usbIn || n)
        ui.serialActivity(ms);
#else
    (void)usbIn;
#endif
#endif
    session.tick(ms);
#if defined(RTK_RADIO_SX1276)
    serviceSerialSpeed();
#endif
    const uint64_t now = now64();
    link.service(now, ms);

    // Bench test mode: Phase 0-style status lines every 5 s, only in the quiet part of a slot.
    static uint64_t lastStatus = 0;
    if (testMode && link.running() && now - lastStatus > 5000000ULL && link.quietPart(now))
    {
        lastStatus = now;
        Reply r;
        host.stats(r);
        // Only the first line (BASE / ROVER) is printed periodically.
        const char *eol = strstr(r.text(), "\r\n");
        host.writeHost(r.text(), eol ? static_cast<size_t>(eol - r.text()) + 2 : r.length());
    }

    // AT+DIAG: status sentence on the data port, in data mode, in the quiet part of a slot.
    static uint32_t lastDiagMs = 0;
    const uint8_t diag = settings.current().diagSeconds;
    if (diag && link.running() && session.mode() == HostSession::Mode::Data &&
        ms - lastDiagMs >= diag * 1000u && link.quietPart(now))
    {
        lastDiagMs = ms;
        sendDiag(now);
    }

#if defined(RTK_HAS_LORASERIAL_UI)
    if (dataSink.activityMs)
    {
        ui.serialActivity(dataSink.activityMs);
        dataSink.activityMs = 0;
    }
    UiState st;
    st.commandMode = session.mode() == HostSession::Mode::Command;
    st.running = link.running();
    st.base = link.role() == Role::Base;
    st.baseWaiting = link.baseWaiting(now);
    st.locked = link.roverLocked();
    st.rssiDbm = link.stats().lastRssi;
    st.radioDisabled = !bandOk || !radio.ok();
    if (ui.service(ms, st) == ButtonEvent::FactoryReset)
    {
        // Train button held 10 s: factory settings (Rover, minimum drive, AT+AUTO=2), saved, restart.
        link.stop();
        settings.restoreDefaults();
        settings.save();
        delay(50);
        NVIC_SystemReset();
    }
#endif
}
