#include "RadioLink.h"

namespace {
constexpr size_t kPacketBytes = rtklora::frame::kPacketBytes;
const uint8_t kSync[] = {0x53, 0x46, 0x48, 0x32};

#if defined(RTK_RADIO_STM32WL)
STM32WLx_Module radioModule;
STM32WLx chip(&radioModule);
Module &mod = radioModule;
#else
Module radioModule(RTK_PIN_CS, RTK_PIN_DIO0, RTK_PIN_RST, RTK_PIN_DIO1);
SX1276 chip(&radioModule);
Module &mod = radioModule;
#endif
} // namespace

bool RadioLink::begin(int8_t power)
{
    ConfigFSK_t config;
    config.frequency = rtklora::channelHz(rtklora::kAcquisitionChannel); // RadioLib 8: Hz
    config.bitRate = rtklora::kBitRate;
    config.frequencyDeviation = rtklora::kDeviationHz;
    config.power = power;
    config.preambleLength = 40;
#if defined(RTK_RADIO_STM32WL)
    chip.setRfSwitchTable(rtkRfSwitchPins, rtkRfSwitchTable);
    chip.tcxoVoltage = RTK_TCXO;
    config.receiverBandwidth = 312000;
    int16_t rc = chip.beginFSK(config);
    if (!rc) rc = chip.setStandbyXOSC(true);
    if (!rc) rc = chip.setDataShaping(RADIOLIB_SHAPING_0_5);
    if (!rc) rc = chip.setEncoding(RADIOLIB_ENCODING_NRZ);
    if (!rc) rc = chip.setSyncWord(const_cast<uint8_t *>(kSync), sizeof(kSync));
    if (!rc) rc = chip.setCRC(0);
    if (!rc) rc = chip.variablePacketLengthMode(kPacketBytes);
#if defined(RTK_XTAL_TRIM)
    if (!rc)
    {
        chip.standby(RADIOLIB_SX126X_STANDBY_XOSC);
        mod.SPIwriteRegister(0x0911, RTK_XTAL_TRIM);
        mod.SPIwriteRegister(0x0912, RTK_XTAL_TRIM);
    }
#endif
#else
    chip.setRfSwitchPins(RTK_PIN_RXEN, RTK_PIN_TXEN);
    config.receiverBandwidth = 250000;
    int16_t rc = chip.beginFSK(config);
    if (!rc) rc = chip.setDataShaping(RADIOLIB_SHAPING_0_5);
    if (!rc) rc = chip.setEncoding(RADIOLIB_ENCODING_NRZ);
    if (!rc) rc = chip.setSyncWord(const_cast<uint8_t *>(kSync), sizeof(kSync));
    if (!rc) rc = chip.setCRC(false);
    if (!rc) rc = chip.variablePacketLengthMode();
    // RadioLib's mode setter caps the payload at one FIFO; the frame is streamed instead.
    if (!rc) rc = mod.SPIsetRegValue(RADIOLIB_SX127X_REG_PAYLOAD_LENGTH_FSK, kPacketBytes);
#endif
    _init = rc;
    if (!rc)
        standby();
    return rc == RADIOLIB_ERR_NONE;
}

bool RadioLink::setPower(int8_t power)
{
    return chip.setOutputPower(power) == RADIOLIB_ERR_NONE;
}

void RadioLink::standby()
{
#if defined(RTK_RADIO_STM32WL)
    chip.standby(RADIOLIB_SX126X_STANDBY_XOSC, true);
#else
    chip.standby();
#endif
}

bool RadioLink::usingTcxo() const
{
#if defined(RTK_RADIO_STM32WL)
    return chip.tcxoVoltage != RadioLibTCXOVoltage_t::VoltageNone;
#else
    return false;
#endif
}

int RadioLink::trimXta()
{
#if defined(RTK_RADIO_STM32WL)
    return ok() ? mod.SPIreadRegister(0x0911) : -1;
#else
    return -1;
#endif
}

int RadioLink::trimXtb()
{
#if defined(RTK_RADIO_STM32WL)
    return ok() ? mod.SPIreadRegister(0x0912) : -1;
#else
    return -1;
#endif
}

bool RadioLink::tune(uint32_t hz)
{
#if defined(RTK_RADIO_STM32WL)
    // Skip RadioLib's image calibration on hops of 20 MHz or more (the radio is deaf while it runs);
    // begin() calibrated for 902-928 MHz. (Phase 0, 0.1.14.)
    return chip.setFrequency(hz, true) == RADIOLIB_ERR_NONE;
#else
    if (chip.setFrequency(hz) != RADIOLIB_ERR_NONE)
        return false;
    // Lock the synthesiser now (FSTX) so the first packet after a hop starts from a locked PLL.
    mod.SPIsetRegValue(RADIOLIB_SX127X_REG_OP_MODE, RADIOLIB_SX127X_FSTX, 2, 0);
    const uint32_t t0 = micros();
    while (micros() - t0 < 2000)
        if (mod.SPIreadRegister(RADIOLIB_SX127X_REG_IRQ_FLAGS_1) & RADIOLIB_SX127X_FLAG_PLL_LOCK)
            break;
    return true;
#endif
}

bool RadioLink::startReceive()
{
    _offset = 0;
    _rxLength = 0;
#if defined(RTK_RADIO_STM32WL)
    return chip.startReceive() == RADIOLIB_ERR_NONE;
#else
    int16_t rc = chip.startReceive();
    if (!rc) rc = mod.SPIsetRegValue(RADIOLIB_SX127X_REG_DIO_MAPPING_1, 0, 7, 4);
    if (!rc) chip.setFifoThreshold(31);
    // Restart the receiver by itself after each packet, without a PLL relock (same channel). (0.1.16)
    if (!rc) rc = mod.SPIsetRegValue(RADIOLIB_SX127X_REG_SYNC_CONFIG, RADIOLIB_SX127X_AUTO_RESTART_RX_MODE_NO_PLL, 7, 6);
    return rc == RADIOLIB_ERR_NONE;
#endif
}

bool RadioLink::rearmReceive()
{
#if defined(RTK_RADIO_STM32WL)
    return startReceive();
#else
    _offset = 0;
    _rxLength = 0;
    return true;
#endif
}

int RadioLink::pollReceive(uint8_t *packet, float &rssiDbm)
{
#if defined(RTK_RADIO_STM32WL)
    if (!(chip.getIrqFlags() & RADIOLIB_SX126X_IRQ_RX_DONE))
        return 0;
    if (chip.getPacketLength() != kPacketBytes)
        return -1;
    if (chip.readData(packet, kPacketBytes) != RADIOLIB_ERR_NONE)
        return -1;
    rssiDbm = chip.getRSSI();
    return 1;
#else
    const uint8_t flags = mod.SPIreadRegister(RADIOLIB_SX127X_REG_IRQ_FLAGS_2);
    if (flags & RADIOLIB_SX127X_FLAG_FIFO_OVERRUN)
        return -1;
    if ((flags & RADIOLIB_SX127X_FLAG_FIFO_LEVEL) && _offset + 32 <= kPacketBytes + 1)
    {
        if (_offset == 0)
        {
            // Not getRSSI(): in FSK it restarts the receiver and leaves standby (0.1.15).
            _rssiRaw = mod.SPIreadRegister(RADIOLIB_SX127X_REG_RSSI_VALUE_FSK);
            _rxLength = mod.SPIreadRegister(RADIOLIB_SX127X_REG_FIFO);
            mod.SPIreadRegisterBurst(RADIOLIB_SX127X_REG_FIFO, 31, packet);
        }
        else
            mod.SPIreadRegisterBurst(RADIOLIB_SX127X_REG_FIFO, 32, packet + _offset - 1);
        _offset += 32;
    }
    if (!(flags & RADIOLIB_SX127X_FLAG_PAYLOAD_READY))
        return 0;
    while (_offset <= kPacketBytes &&
           !(mod.SPIreadRegister(RADIOLIB_SX127X_REG_IRQ_FLAGS_2) & RADIOLIB_SX127X_FLAG_FIFO_EMPTY))
    {
        const uint8_t b = mod.SPIreadRegister(RADIOLIB_SX127X_REG_FIFO);
        if (_offset)
            packet[_offset - 1] = b;
        else
            _rxLength = b;
        ++_offset;
    }
    rssiDbm = -0.5f * _rssiRaw;
    return _rxLength == kPacketBytes && _offset == kPacketBytes + 1 ? 1 : -1;
#endif
}

bool RadioLink::stage(const uint8_t *packet)
{
#if defined(RTK_RADIO_STM32WL)
    RadioModeConfig_t config{};
    config.transmit.data = packet;
    config.transmit.len = kPacketBytes;
    return chip.stageMode(RADIOLIB_RADIO_MODE_TX, &config) == RADIOLIB_ERR_NONE;
#else
    // Stage from FSTX (PLL kept locked), not standby. Length byte + 63 bytes fill the FIFO;
    // pollTransmit() streams the rest.
    mod.SPIsetRegValue(RADIOLIB_SX127X_REG_OP_MODE, RADIOLIB_SX127X_FSTX, 2, 0);
    // E19 PA enable (TXEN) now, not at launch: after standby() it is off, and the first packet after a hop
    // (D0) would start while the PA is still coming up, weakening its preamble and sync word. D1 and P are
    // staged straight after the previous packet with TXEN still on. No RF out: the SX1276 PA is off in FSTX.
    // (0.3.5, 23 Dec 2026: D0 was never received near sensitivity although D1 and P were.)
    mod.setRfSwitchState(Module::MODE_TX);
    chip.clearIrqFlags(RADIOLIB_SX127X_FLAGS_ALL);
    mod.SPIwriteRegister(RADIOLIB_SX127X_REG_FIFO_THRESH, RADIOLIB_SX127X_TX_START_FIFO_NOT_EMPTY | 31);
    mod.SPIwriteRegister(RADIOLIB_SX127X_REG_FIFO, kPacketBytes);
    mod.SPIwriteRegisterBurst(RADIOLIB_SX127X_REG_FIFO, packet, 63);
    _tx = packet;
    _offset = 63;
    return true;
#endif
}

bool RadioLink::launch()
{
#if defined(RTK_RADIO_STM32WL)
    return chip.launchMode() == RADIOLIB_ERR_NONE;
#else
    mod.setRfSwitchState(Module::MODE_TX);
    return mod.SPIsetRegValue(RADIOLIB_SX127X_REG_OP_MODE, RADIOLIB_SX127X_TX, 2, 0) == RADIOLIB_ERR_NONE;
#endif
}

int RadioLink::pollTransmit()
{
#if defined(RTK_RADIO_STM32WL)
    return (chip.getIrqFlags() & RADIOLIB_SX126X_IRQ_TX_DONE) ? 1 : 0;
#else
    const uint8_t flags = mod.SPIreadRegister(RADIOLIB_SX127X_REG_IRQ_FLAGS_2);
    if (flags & RADIOLIB_SX127X_FLAG_PACKET_SENT)
        return _offset == kPacketBytes ? 1 : -1;
    if (_offset < kPacketBytes)
    {
        if (flags & RADIOLIB_SX127X_FLAG_FIFO_EMPTY)
            return -1;
        if (!(flags & RADIOLIB_SX127X_FLAG_FIFO_LEVEL))
        {
            const size_t remaining = kPacketBytes - _offset;
            const size_t count = remaining < 32 ? remaining : 32;
            mod.SPIwriteRegisterBurst(RADIOLIB_SX127X_REG_FIFO, _tx + _offset, count);
            _offset += count;
        }
    }
    return 0;
#endif
}

uint8_t RadioLink::noiseByte()
{
    if (!ok())
        return 0;
    return chip.randomByte();
}
