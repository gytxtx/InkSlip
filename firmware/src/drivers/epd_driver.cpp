#include "epd_driver.h"

#include "board_config.h"
#include "platform/platform_hal.h"

#if INKSLIP_TARGET_EMBEDDED

#if defined(INKSLIP_PANEL_GDEM029A01)
#include <Arduino.h>
#include <SPI.h>
#include <epd/GxEPD2_290.h>
#include "progmem.h"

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

inline uint8_t reverseBits8(uint8_t v) {
    static const uint8_t kRev4[16] INKSLIP_PROGMEM = {
        0x0u, 0x8u, 0x4u, 0xCu, 0x2u, 0xAu, 0x6u, 0xEu,
        0x1u, 0x9u, 0x5u, 0xDu, 0x3u, 0xBu, 0x7u, 0xFu,
    };
    return static_cast<uint8_t>(
        (INKSLIP_PGM_READ_U8(&kRev4[v & 0x0Fu]) << 4) | INKSLIP_PGM_READ_U8(&kRev4[v >> 4]));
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
    //   lx = fbW - 1 - physY (constant across a physical row), ly = physX.
    // Transfer in 32-row strips -> max 16 * 32 = 512 bytes stack buffer.
    constexpr int16_t kStripRows = 32;
    uint8_t stripBuf[16 * kStripRows];
    const int16_t stripRowBytes = static_cast<int16_t>((physW + 7) >> 3);
    const size_t srcRowBytes = static_cast<size_t>((fbW + 7u) >> 3);
    const uint8_t xorMask = inverted_ ? 0xFFu : 0x00u;
    const int16_t maxFbH = static_cast<int16_t>(fbH);
    const int16_t maxFbW = static_cast<int16_t>(fbW);

    for (int16_t yOff = 0; yOff < physH; yOff += kStripRows) {
        const int16_t curH = ((yOff + kStripRows) <= physH) ? kStripRows : static_cast<int16_t>(physH - yOff);
        for (int16_t r = 0; r < curH; ++r) {
            const int16_t lx = static_cast<int16_t>(maxFbW - 1 - (physY + yOff + r));
            uint8_t* dstRow = stripBuf + static_cast<size_t>(r) * stripRowBytes;
            if (lx < 0 || lx >= maxFbW) {
                std::memset(dstRow, static_cast<uint8_t>(0xFFu ^ xorMask), static_cast<size_t>(stripRowBytes));
                continue;
            }
            const size_t srcColByte = static_cast<size_t>(lx >> 3);
            const uint8_t srcBitMask = static_cast<uint8_t>(0x80u >> (lx & 7));
            for (int16_t bx = 0; bx < stripRowBytes; ++bx) {
                const int16_t ly0 = static_cast<int16_t>(physX + (bx << 3));
                uint8_t outByte = 0xFFu;
                if (ly0 >= 0 && ly0 + 8 <= maxFbH) {
                    const uint8_t* p = fb + static_cast<size_t>(ly0) * srcRowBytes + srcColByte;
                    if ((*p & srcBitMask) == 0u) outByte &= 0x7Fu;
                    p += srcRowBytes;
                    if ((*p & srcBitMask) == 0u) outByte &= 0xBFu;
                    p += srcRowBytes;
                    if ((*p & srcBitMask) == 0u) outByte &= 0xDFu;
                    p += srcRowBytes;
                    if ((*p & srcBitMask) == 0u) outByte &= 0xEFu;
                    p += srcRowBytes;
                    if ((*p & srcBitMask) == 0u) outByte &= 0xF7u;
                    p += srcRowBytes;
                    if ((*p & srcBitMask) == 0u) outByte &= 0xFBu;
                    p += srcRowBytes;
                    if ((*p & srcBitMask) == 0u) outByte &= 0xFDu;
                    p += srcRowBytes;
                    if ((*p & srcBitMask) == 0u) outByte &= 0xFEu;
                } else {
                    for (int16_t bit = 0; bit < 8; ++bit) {
                        const int16_t ly = static_cast<int16_t>(ly0 + bit);
                        if (ly >= 0 && ly < maxFbH &&
                            (fb[static_cast<size_t>(ly) * srcRowBytes + srcColByte] & srcBitMask) == 0u) {
                            outByte &= static_cast<uint8_t>(~(0x80u >> bit));
                        }
                    }
                }
                dstRow[bx] = static_cast<uint8_t>(outByte ^ xorMask);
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
    auto writeRegion = [&](int16_t x, int16_t y, int16_t w, int16_t h) {
        if (portrait) {
            writePortrait180Strip(framebuffer, x, y, w, h);
        } else {
            writeRotatedStrip(framebuffer, width, height, x, y, w, h);
        }
    };

    if (mode == hal::RefreshMode::kPartialRect && !dirty.empty()) {
        const hal::Rect phys = hal::mapLogicalDirtyToPhysical(
            width, height, dirty, board::kPanelPhysicalWidth, board::kPanelPhysicalHeight);
        if (!phys.empty()) {
            writeRegion(phys.x, phys.y, phys.w, phys.h);
            g_epd.refresh(phys.x, phys.y, phys.w, phys.h);
            // IL3820 ping-pong RAM sync: write the same strip again after refresh().
            writeRegion(phys.x, phys.y, phys.w, phys.h);
            g_epd.powerOff();
            bus_.release();
            return;
        }
    }

    writeRegion(0, 0, board::kPanelPhysicalWidth, board::kPanelPhysicalHeight);
    g_epd.refresh(mode != hal::RefreshMode::kFullClean);
    // Sync second controller RAM buffer for clean subsequent partial refreshes.
    writeRegion(0, 0, board::kPanelPhysicalWidth, board::kPanelPhysicalHeight);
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
