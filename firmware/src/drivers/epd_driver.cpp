#include "epd_driver.h"

#include "board_config.h"
#include "platform/platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED

#if defined(INKSLIP_PANEL_GDEM029A01)
#include <Arduino.h>
#include <SPI.h>
#include <epd/GxEPD2_290.h>

namespace drivers {

namespace {

GxEPD2_290 g_epd(board::kPinEpdCs, board::kPinEpdDc, board::kPinEpdRst, board::kPinEpdBusy);

// Official A01/IL3820 border waveform control (0x3C = 0x33) prevents gray/black panel borders.
void sendBorderWaveformClear() {
    SPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    digitalWrite(board::kPinEpdDc, LOW);
    digitalWrite(board::kPinEpdCs, LOW);
    SPI.transfer(0x3C);
    digitalWrite(board::kPinEpdDc, HIGH);
    digitalWrite(board::kPinEpdCs, HIGH);
    digitalWrite(board::kPinEpdCs, LOW);
    SPI.transfer(0x33);
    digitalWrite(board::kPinEpdCs, HIGH);
    SPI.endTransaction();
}

// Read 1-bit pixel from logical 296x128 framebuffer (1=white, 0=black).
inline bool readFbWhite(const uint8_t* fb, uint16_t fbW, int16_t lx, int16_t ly) {
    const uint16_t rowBytes = (fbW + 7u) >> 3;
    const uint8_t b = fb[static_cast<size_t>(ly) * rowBytes + static_cast<size_t>(lx >> 3)];
    return (b & (0x80u >> (lx & 7))) != 0;
}

inline uint8_t reverseBits8(uint8_t v) {
    static constexpr uint8_t kRev4[16] = {
        0x0u, 0x8u, 0x4u, 0xCu, 0x2u, 0xAu, 0x6u, 0xEu,
        0x1u, 0x9u, 0x5u, 0xDu, 0x3u, 0xBu, 0x7u, 0xFu,
    };
    return static_cast<uint8_t>((kRev4[v & 0x0Fu] << 4) | kRev4[v >> 4]);
}

void writePortrait180(const uint8_t* fb) {
    constexpr int16_t kStripRows = 32;
    constexpr int16_t kRowBytes = 16;  // 128 / 8
    constexpr int16_t kPhysH = static_cast<int16_t>(board::kPanelPhysicalHeight);
    uint8_t stripBuf[kRowBytes * kStripRows];
    for (int16_t yOff = 0; yOff < kPhysH; yOff += kStripRows) {
        const int16_t curH = ((yOff + kStripRows) <= kPhysH) ? kStripRows : static_cast<int16_t>(kPhysH - yOff);
        for (int16_t r = 0; r < curH; ++r) {
            const int16_t ly = static_cast<int16_t>(kPhysH - 1 - (yOff + r));
            const uint8_t* srcRow = fb + static_cast<size_t>(ly) * kRowBytes;
            uint8_t* dstRow = stripBuf + static_cast<size_t>(r) * kRowBytes;
            for (int16_t bx = 0; bx < kRowBytes; ++bx) {
                dstRow[bx] = reverseBits8(srcRow[kRowBytes - 1 - bx]);
            }
        }
        g_epd.writeImage(stripBuf, 0, yOff, board::kPanelPhysicalWidth, curH, false, false, false);
    }
}

}  // namespace

EpdDriver::EpdDriver(BusManager& bus) : bus_(bus) {}

void EpdDriver::init() {
    bus_.acquire(BusMode::kSpiEpd);
    g_epd.init(0, true, 10, false);
    sendBorderWaveformClear();
    initialized_ = true;
    bus_.release();
}

void EpdDriver::writeRotatedStrip(const uint8_t* fb, uint16_t fbW, uint16_t fbH,
                                  int16_t physX, int16_t physY, int16_t physW, int16_t physH) {
    // Physical panel: 128 x 296; Logical landscape (rotation 3: 270 deg CW, matches stock A7):
    //   physX = ly,  physY = fbW - 1 - lx
    //   -> lx = fbW - 1 - physY, ly = physX
    // Transfer in 32-row strips -> max 16 * 32 = 512 bytes stack buffer.
    constexpr int16_t kStripRows = 32;
    uint8_t stripBuf[16 * kStripRows];
    const int16_t stripRowBytes = static_cast<int16_t>((physW + 7) >> 3);

    for (int16_t yOff = 0; yOff < physH; yOff += kStripRows) {
        const int16_t curH = ((yOff + kStripRows) <= physH) ? kStripRows : static_cast<int16_t>(physH - yOff);
        for (int16_t r = 0; r < curH; ++r) {
            const int16_t py = static_cast<int16_t>(physY + yOff + r);
            const int16_t lx = static_cast<int16_t>(fbW - 1 - py);
            for (int16_t bx = 0; bx < stripRowBytes; ++bx) {
                uint8_t outByte = 0xFF;
                for (int16_t bit = 0; bit < 8; ++bit) {
                    const int16_t px = static_cast<int16_t>(physX + (bx << 3) + bit);
                    const int16_t ly = px;
                    if (lx >= 0 && lx < static_cast<int16_t>(fbW) &&
                        ly >= 0 && ly < static_cast<int16_t>(fbH)) {
                        if (!readFbWhite(fb, fbW, lx, ly)) {
                            outByte &= static_cast<uint8_t>(~(0x80u >> bit));
                        }
                    }
                }
                stripBuf[r * stripRowBytes + bx] = outByte;
            }
        }
        g_epd.writeImage(stripBuf, physX, static_cast<int16_t>(physY + yOff), physW, curH, false, false, false);
    }
}

void EpdDriver::flush(const uint8_t* framebuffer, uint16_t width, uint16_t height,
                      hal::RefreshMode mode, const hal::Rect& dirty) {
    if (!framebuffer || mode == hal::RefreshMode::kNone) {
        return;
    }
    bus_.acquire(BusMode::kSpiEpd);
    if (!initialized_) {
        g_epd.init(0, true, 10, false);
        sendBorderWaveformClear();
        initialized_ = true;
    }

    // Portrait (128x296) rotated 180 deg to match upright physical orientation (USB bottom).
    if (width == board::kPanelPhysicalWidth && height == board::kPanelPhysicalHeight) {
        writePortrait180(framebuffer);
        g_epd.refresh(mode == hal::RefreshMode::kPartialFull);
        writePortrait180(framebuffer);
        g_epd.powerOff();
        bus_.release();
        return;
    }

    if (mode == hal::RefreshMode::kPartialRect && !dirty.empty()) {
        // Map logical dirty rect to rotation-3 physical coordinates (8-px aligned on physical X)
        int16_t physX0 = static_cast<int16_t>(dirty.y & ~7);
        int16_t physX1 = static_cast<int16_t>((dirty.bottom() + 7) & ~7);
        if (physX0 < 0) physX0 = 0;
        if (physX1 > static_cast<int16_t>(board::kPanelPhysicalWidth)) {
            physX1 = static_cast<int16_t>(board::kPanelPhysicalWidth);
        }
        int16_t physY0 = static_cast<int16_t>(width - dirty.right());
        int16_t physY1 = static_cast<int16_t>(width - dirty.x);
        if (physY0 < 0) physY0 = 0;
        if (physY1 > static_cast<int16_t>(board::kPanelPhysicalHeight)) {
            physY1 = static_cast<int16_t>(board::kPanelPhysicalHeight);
        }
        const int16_t pw = static_cast<int16_t>(physX1 - physX0);
        const int16_t ph = static_cast<int16_t>(physY1 - physY0);
        if (pw > 0 && ph > 0) {
            writeRotatedStrip(framebuffer, width, height, physX0, physY0, pw, ph);
            g_epd.refresh(physX0, physY0, pw, ph);
            // IL3820 ping-pong RAM sync: write the same strip again after refresh()
            writeRotatedStrip(framebuffer, width, height, physX0, physY0, pw, ph);
            g_epd.powerOff();
            bus_.release();
            return;
        }
    }

    writeRotatedStrip(framebuffer, width, height, 0, 0,
                      board::kPanelPhysicalWidth, board::kPanelPhysicalHeight);
    g_epd.refresh(mode == hal::RefreshMode::kPartialFull);
    // Sync second controller RAM buffer for clean subsequent partial refreshes
    writeRotatedStrip(framebuffer, width, height, 0, 0,
                      board::kPanelPhysicalWidth, board::kPanelPhysicalHeight);
    g_epd.powerOff();
    bus_.release();
}

void EpdDriver::powerOff() {
    bus_.acquire(BusMode::kSpiEpd);
    if (initialized_) {
        g_epd.powerOff();
    }
    bus_.release();
}

void EpdDriver::hibernate() {
    bus_.acquire(BusMode::kSpiEpd);
    if (initialized_) {
        g_epd.hibernate();
        initialized_ = false;
    }
    bus_.release();
}

}  // namespace drivers

#else  // No display panel configured for this board profile (e.g. generic SoC bring-up)

namespace drivers {

EpdDriver::EpdDriver(BusManager& bus) : bus_(bus) {}

void EpdDriver::init() {
    initialized_ = false;
}

void EpdDriver::writeRotatedStrip(const uint8_t* /*fb*/, uint16_t /*fbW*/, uint16_t /*fbH*/,
                                  int16_t /*physX*/, int16_t /*physY*/, int16_t /*physW*/, int16_t /*physH*/) {}

void EpdDriver::flush(const uint8_t* /*framebuffer*/, uint16_t /*width*/, uint16_t /*height*/,
                      hal::RefreshMode /*mode*/, const hal::Rect& /*dirty*/) {}

void EpdDriver::powerOff() {}

void EpdDriver::hibernate() {
    initialized_ = false;
}

}  // namespace drivers

#endif  // INKSLIP_PANEL_GDEM029A01
#endif  // INKSLIP_TARGET_EMBEDDED
