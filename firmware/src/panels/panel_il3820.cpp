#include "panel_il3820.h"

#include "boards/board_select.h"
#include "platform/platform_hal.h"
#include "progmem.h"

#if INKSLIP_TARGET_EMBEDDED && defined(INKSLIP_PANEL_IL3820)
#include <Arduino.h>
#include <SPI.h>

namespace panels {

namespace {

// Standard IL3820 / SSD1608 30-byte LUT waveforms for 2.9" GDEM029A01 (MIT / datasheet values).
static const uint8_t kLutFull[30] INKSLIP_PROGMEM = {
    0x50, 0xAA, 0x55, 0xAA, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xFF, 0xFF, 0x1F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static const uint8_t kLutPartial[30] INKSLIP_PROGMEM = {
    0x10, 0x18, 0x18, 0x08, 0x18, 0x18, 0x08, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x13, 0x14, 0x44, 0x12, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

constexpr uint32_t kEpdSpiHz = 4000000u;

}  // namespace

bool PanelIl3820::resetHardware() {
    pinMode(board::kPinEpdRst, OUTPUT);
    pinMode(board::kPinEpdBusy, INPUT);
    digitalWrite(board::kPinEpdRst, HIGH);
    platform::delayMs(10u);
    digitalWrite(board::kPinEpdRst, LOW);
    platform::delayMs(10u);
    digitalWrite(board::kPinEpdRst, HIGH);
    platform::delayMs(10u);
    return waitBusy(1000u);
}

bool PanelIl3820::waitBusy(uint32_t timeoutMs) {
    const uint32_t start = platform::millisNow();
    while (digitalRead(board::kPinEpdBusy) == HIGH) {
        if ((platform::millisNow() - start) >= timeoutMs) {
            busyMs_ = platform::millisNow() - start;
            ++timeouts_;
            return false;
        }
        platform::delayMs(1u);
        platform::yieldCpu();
    }
    busyMs_ = platform::millisNow() - start;
    return true;
}

void PanelIl3820::sendCommand(uint8_t cmd) {
    SPI.beginTransaction(SPISettings(kEpdSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(board::kPinEpdDc, LOW);
    digitalWrite(board::kPinEpdCs, LOW);
    SPI.transfer(cmd);
    digitalWrite(board::kPinEpdCs, HIGH);
    SPI.endTransaction();
}

void PanelIl3820::sendData(uint8_t data) {
    SPI.beginTransaction(SPISettings(kEpdSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(board::kPinEpdDc, HIGH);
    digitalWrite(board::kPinEpdCs, LOW);
    SPI.transfer(data);
    digitalWrite(board::kPinEpdCs, HIGH);
    SPI.endTransaction();
}

void PanelIl3820::sendDataPgm(const uint8_t* data, size_t len) {
    SPI.beginTransaction(SPISettings(kEpdSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(board::kPinEpdDc, HIGH);
    digitalWrite(board::kPinEpdCs, LOW);
    for (size_t i = 0; i < len; ++i) {
        SPI.transfer(INKSLIP_PGM_READ_U8(data + i));
    }
    digitalWrite(board::kPinEpdCs, HIGH);
    SPI.endTransaction();
}

void PanelIl3820::loadLut(bool partial) {
    sendCommand(0x32u);
    sendDataPgm(partial ? kLutPartial : kLutFull, 30u);
}

bool PanelIl3820::initController(bool partial) {
    const bool updateBorder = !initialized_ || inverted_ != requestedInverted_;
    if (!initialized_) {
        if (!resetHardware()) return false;
        sendCommand(0x01u);  // Driver output control: 296 gates
        sendData(static_cast<uint8_t>((board::kPanelPhysicalHeight - 1u) & 0xFFu));
        sendData(static_cast<uint8_t>(((board::kPanelPhysicalHeight - 1u) >> 8) & 0x01u));
        sendData(0x00u);

        sendCommand(0x0Cu);  // Booster soft start
        sendData(0xD7u);
        sendData(0xD6u);
        sendData(0x9Du);

        sendCommand(0x2Cu);  // VCOM voltage
        sendData(0xA8u);

        sendCommand(0x3Au);  // Dummy line period
        sendData(0x1Au);

        sendCommand(0x3Bu);  // Gate time
        sendData(0x08u);

        sendCommand(0x11u);  // Data entry mode: X inc, Y inc
        sendData(0x03u);
    }
    if (updateBorder) {
        // IL3820 3Ch, bits 1:0 select GS0->GS0 (dark) or GS1->GS1 (light).
        inverted_ = requestedInverted_;
        sendCommand(0x3Cu);
        sendData(inverted_ ? 0x30u : 0x33u);
    }
    if (!initialized_ || lastPartial_ != partial) {
        loadLut(partial);
        initialized_ = true;
        lastPartial_ = partial;
    }
    return true;
}

void PanelIl3820::setRamWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1) {
    sendCommand(0x44u);  // Set RAM X address start/end (in bytes)
    sendData(static_cast<uint8_t>(x0 >> 3));
    sendData(static_cast<uint8_t>(x1 >> 3));

    sendCommand(0x45u);  // Set RAM Y address start/end
    sendData(static_cast<uint8_t>(y0 & 0xFFu));
    sendData(static_cast<uint8_t>((y0 >> 8) & 0x01u));
    sendData(static_cast<uint8_t>(y1 & 0xFFu));
    sendData(static_cast<uint8_t>((y1 >> 8) & 0x01u));

    sendCommand(0x4Eu);  // Set RAM X address counter
    sendData(static_cast<uint8_t>(x0 >> 3));

    sendCommand(0x4Fu);  // Set RAM Y address counter
    sendData(static_cast<uint8_t>(y0 & 0xFFu));
    sendData(static_cast<uint8_t>((y0 >> 8) & 0x01u));
}

void PanelIl3820::writeRegion(const uint8_t* fb, uint16_t fbW, uint16_t fbH,
                              uint16_t physX, uint16_t physY, uint16_t physW, uint16_t physH) {
    if (physW == 0u || physH == 0u) return;
    setRamWindow(physX, physY, static_cast<uint16_t>(physX + physW - 1u),
                 static_cast<uint16_t>(physY + physH - 1u));

    sendCommand(0x24u);  // Write RAM
    const uint8_t xorMask = inverted_ ? 0xFFu : 0x00u;
    const uint16_t rowBytes = static_cast<uint16_t>((fbW + 7u) / 8u);
    const uint16_t physRowBytes = static_cast<uint16_t>((physW + 7u) / 8u);

    SPI.beginTransaction(SPISettings(kEpdSpiHz, MSBFIRST, SPI_MODE0));
    digitalWrite(board::kPinEpdDc, HIGH);
    digitalWrite(board::kPinEpdCs, LOW);

    for (uint16_t dy = 0; dy < physH; ++dy) {
        const uint16_t py = static_cast<uint16_t>(physY + dy);
        for (uint16_t bx = 0; bx < physRowBytes; ++bx) {
            const uint16_t px0 = static_cast<uint16_t>(physX + (bx << 3));
            uint8_t outByte = 0xFFu;
            for (uint8_t bit = 0; bit < 8u; ++bit) {
                const uint16_t px = static_cast<uint16_t>(px0 + bit);
                // Canvas already rotates portrait into landscape RAM. The same
                // physical mapping gives 270 degrees landscape and 180 portrait.
                const uint16_t sx = static_cast<uint16_t>(fbW - 1u - py);
                const uint16_t sy = px;
                if (sx < fbW && sy < fbH) {
                    const uint8_t src = fb[static_cast<size_t>(sy) * rowBytes + (sx >> 3)];
                    if ((src & (0x80u >> (sx & 7u))) == 0u) {
                        outByte &= static_cast<uint8_t>(~(0x80u >> bit));
                    }
                }
            }
            SPI.transfer(static_cast<uint8_t>(outByte ^ xorMask));
        }
    }

    digitalWrite(board::kPinEpdCs, HIGH);
    SPI.endTransaction();
}

void PanelIl3820::startUpdate(bool partial) {
    sendCommand(0x22u);  // Display Update Control 2
    sendData(partial ? 0xC4u : 0xC7u);
    sendCommand(0x20u);  // Master Activation
    refreshHeap_ = platform::freeHeapBytes();
}

bool PanelIl3820::init() {
    drivers::BusGuard guard(bus_, drivers::BusMode::kSpiEpd);
    if (!guard.acquired()) return false;
    return initController(false);
}

bool PanelIl3820::flush(const uint8_t* framebuffer, uint16_t width, uint16_t height,
                        bool portrait, core::RefreshMode mode, core::Rect dirty) {
    if (!framebuffer || mode == core::RefreshMode::kNone) return true;
    if (pending_ && !pollComplete()) return false;
    drivers::BusGuard guard(bus_, drivers::BusMode::kSpiEpd);
    if (!guard.acquired()) return false;

    const uint32_t start = platform::millisNow();
    const bool partial = mode != core::RefreshMode::kFullClean && initialized_ &&
                         inverted_ == requestedInverted_;
    if (!initController(partial)) return false;

    // Map logical dirty rect to 8px-aligned physical panel window (128x296).
    uint16_t px = 0, py = 0, pw = board::kPanelPhysicalWidth, ph = board::kPanelPhysicalHeight;
    if (partial && mode == core::RefreshMode::kPartialRect && !dirty.empty() && !portrait) {
        const int16_t x0 = static_cast<int16_t>(dirty.y & ~7);
        const int16_t x1 = static_cast<int16_t>((dirty.bottom() + 7) & ~7);
        const int16_t y0 = static_cast<int16_t>(width - dirty.right());
        const int16_t y1 = static_cast<int16_t>(width - dirty.x);
        const int16_t cx0 = x0 < 0 ? 0 : x0;
        const int16_t cx1 = x1 > static_cast<int16_t>(board::kPanelPhysicalWidth)
                                ? static_cast<int16_t>(board::kPanelPhysicalWidth)
                                : x1;
        const int16_t cy0 = y0 < 0 ? 0 : y0;
        const int16_t cy1 = y1 > static_cast<int16_t>(board::kPanelPhysicalHeight)
                                ? static_cast<int16_t>(board::kPanelPhysicalHeight)
                                : y1;
        if (cx1 > cx0 && cy1 > cy0) {
            px = static_cast<uint16_t>(cx0);
            py = static_cast<uint16_t>(cy0);
            pw = static_cast<uint16_t>(cx1 - cx0);
            ph = static_cast<uint16_t>(cy1 - cy0);
        }
    }

    writeRegion(framebuffer, width, height, px, py, pw, ph);
    startUpdate(partial);
    // Release BusGuard immediately so GPIO0 (Middle Key) returns to INPUT_PULLUP
    // and loop() stays responsive during the 420-1720 ms e-ink BUSY waveform.
    pendingFb_ = framebuffer;
    pendingW_ = width;
    pendingH_ = height;
    pendingPx_ = px;
    pendingPy_ = py;
    pendingPw_ = pw;
    pendingPh_ = ph;
    pendingStartMs_ = start;
    pendingBusyStartMs_ = platform::millisNow();
    completeError_ = false;
    pending_ = true;
    return true;
}

bool PanelIl3820::pollComplete() {
    if (!pending_) return true;
    const uint32_t now = platform::millisNow();
    if (digitalRead(board::kPinEpdBusy) == HIGH) {
        if ((now - pendingBusyStartMs_) >= 4000u) {
            busyMs_ = now - pendingBusyStartMs_;
            ++timeouts_;
            initialized_ = false;
            pending_ = false;
            pendingFb_ = nullptr;
            completeError_ = true;
            return true;
        }
        return false;
    }

    // BUSY went LOW: acquire SPI briefly to mirror the region into the second IL3820 RAM bank.
    drivers::BusGuard guard(bus_, drivers::BusMode::kSpiEpd);
    if (!guard.acquired()) {
        // Middle key may be held right now; retry safely on the next loop tick.
        if ((now - pendingBusyStartMs_) >= 6000u) {
            busyMs_ = now - pendingBusyStartMs_;
            ++timeouts_;
            initialized_ = false;
            pending_ = false;
            pendingFb_ = nullptr;
            completeError_ = true;
            return true;
        }
        return false;
    }
    busyMs_ = now - pendingBusyStartMs_;
    if (pendingFb_) {
        writeRegion(pendingFb_, pendingW_, pendingH_,
                    pendingPx_, pendingPy_, pendingPw_, pendingPh_);
    }
    lastFlushMs_ = platform::millisNow() - pendingStartMs_;
    pending_ = false;
    pendingFb_ = nullptr;
    return true;
}

bool PanelIl3820::consumeCompleteError() {
    const bool err = completeError_;
    completeError_ = false;
    return err;
}

bool PanelIl3820::waitIdle(uint32_t timeoutMs) {
    const uint32_t start = platform::millisNow();
    while (pending_) {
        if (pollComplete()) break;
        if ((platform::millisNow() - start) >= timeoutMs) {
            busyMs_ = platform::millisNow() - pendingBusyStartMs_;
            ++timeouts_;
            initialized_ = false;
            pending_ = false;
            pendingFb_ = nullptr;
            completeError_ = true;
            return false;
        }
        platform::delayMs(2u);
        platform::yieldCpu();
    }
    return !consumeCompleteError();
}

void PanelIl3820::powerOff() {
    (void)waitIdle(4500u);
    drivers::BusGuard guard(bus_, drivers::BusMode::kSpiEpd);
    if (!guard.acquired() || !initialized_) return;
    sendCommand(0x22u);
    sendData(0x83u);
    sendCommand(0x20u);
    waitBusy(1000u);
}

core::Status PanelIl3820::hibernate() {
    if (!waitIdle(4500u)) return core::Status::Fail(core::ErrorCode::kTimeout);
    drivers::BusGuard guard(bus_, drivers::BusMode::kSpiEpd);
    if (!guard.acquired()) return guard.status();
    if (!initialized_) return core::Status::Fail(core::ErrorCode::kIoError);
    if (!waitBusy(1000u)) {
        initialized_ = false;
        return core::Status::Fail(core::ErrorCode::kTimeout);
    }
    sendCommand(0x10u);
    sendData(0x01u);
    initialized_ = false;
    return core::Status::Ok();
}

}  // namespace panels

#else

namespace panels {

bool PanelIl3820::init() { return false; }
bool PanelIl3820::flush(const uint8_t*, uint16_t, uint16_t, bool, core::RefreshMode, core::Rect) {
    return true;
}
bool PanelIl3820::pollComplete() { return true; }
bool PanelIl3820::consumeCompleteError() { return false; }
bool PanelIl3820::waitIdle(uint32_t) { return true; }
void PanelIl3820::powerOff() {}
core::Status PanelIl3820::hibernate() { return core::Status::Ok(); }

}  // namespace panels

#endif
