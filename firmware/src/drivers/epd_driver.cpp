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

}  // namespace

EpdDriver::EpdDriver(BusManager& bus) : bus_(bus) {}

void EpdDriver::init() {
    bus_.acquire(BusMode::kSpiEpd);
    g_epd.init(0, true, 10, false);
    sendBorderWaveformClear();
    initialized_ = true;
    bus_.release();
}

void EpdDriver::writePortrait180Strip(const uint8_t* fb,
                                      int16_t physX, int16_t physY, int16_t physW, int16_t physH) {
    constexpr int16_t kStripRows = 32;
    constexpr int16_t kFullRowBytes = 16;  // 128 / 8
    constexpr int16_t kPhysH = static_cast<int16_t>(board::kPanelPhysicalHeight);
    const int16_t stripRowBytes = static_cast<int16_t>((physW + 7) >> 3);
    const int16_t physXByte = static_cast<int16_t>(physX >> 3);
    const uint8_t xorMask = inverted_ ? 0xFFu : 0x00u;
    uint8_t stripBuf[kFullRowBytes * kStripRows];
    for (int16_t yOff = 0; yOff < physH; yOff += kStripRows) {
        const int16_t curH = ((yOff + kStripRows) <= physH) ? kStripRows : static_cast<int16_t>(physH - yOff);
        for (int16_t r = 0; r < curH; ++r) {
            const int16_t ly = static_cast<int16_t>(kPhysH - 1 - (physY + yOff + r));
            const uint8_t* srcRow = fb + static_cast<size_t>(ly) * kFullRowBytes;
            uint8_t* dstRow = stripBuf + static_cast<size_t>(r) * stripRowBytes;
            for (int16_t bx = 0; bx < stripRowBytes; ++bx) {
                const int16_t srcBx = static_cast<int16_t>(kFullRowBytes - 1 - (physXByte + bx));
                dstRow[bx] = static_cast<uint8_t>(reverseBits8(srcRow[srcBx]) ^ xorMask);
            }
        }
        g_epd.writeImage(stripBuf, physX, static_cast<int16_t>(physY + yOff), physW, curH, false, false, false);
    }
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
    const uint8_t xorMask = inverted_ ? 0xFFu : 0x00u;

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
                stripBuf[r * stripRowBytes + bx] = static_cast<uint8_t>(outByte ^ xorMask);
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

    const bool portrait = (width == board::kPanelPhysicalWidth && height == board::kPanelPhysicalHeight);

    if (mode == hal::RefreshMode::kPartialRect && !dirty.empty()) {
        const hal::Rect phys = hal::mapLogicalDirtyToPhysical(
            width, height, dirty, board::kPanelPhysicalWidth, board::kPanelPhysicalHeight);
        if (!phys.empty()) {
            if (portrait) {
                writePortrait180Strip(framebuffer, phys.x, phys.y, phys.w, phys.h);
            } else {
                writeRotatedStrip(framebuffer, width, height, phys.x, phys.y, phys.w, phys.h);
            }
            g_epd.refresh(phys.x, phys.y, phys.w, phys.h);
            // IL3820 ping-pong RAM sync: write the same strip again after refresh()
            if (portrait) {
                writePortrait180Strip(framebuffer, phys.x, phys.y, phys.w, phys.h);
            } else {
                writeRotatedStrip(framebuffer, width, height, phys.x, phys.y, phys.w, phys.h);
            }
            g_epd.powerOff();
            bus_.release();
            return;
        }
    }

    if (portrait) {
        writePortrait180Strip(framebuffer, 0, 0,
                              board::kPanelPhysicalWidth, board::kPanelPhysicalHeight);
        g_epd.refresh(mode != hal::RefreshMode::kFullClean);
        writePortrait180Strip(framebuffer, 0, 0,
                              board::kPanelPhysicalWidth, board::kPanelPhysicalHeight);
    } else {
        writeRotatedStrip(framebuffer, width, height, 0, 0,
                          board::kPanelPhysicalWidth, board::kPanelPhysicalHeight);
        g_epd.refresh(mode != hal::RefreshMode::kFullClean);
        // Sync second controller RAM buffer for clean subsequent partial refreshes
        writeRotatedStrip(framebuffer, width, height, 0, 0,
                          board::kPanelPhysicalWidth, board::kPanelPhysicalHeight);
    }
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

void EpdDriver::writePortrait180Strip(const uint8_t* /*fb*/,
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
