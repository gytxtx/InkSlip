#pragma once

#include <cstdint>
#include "bus_manager.h"
#include "display_types.h"

namespace drivers {

// Zero-double-buffer E-Ink display driver wrapping GxEPD2_290 (GDEM029A01).
// Rotates logical 296x128 landscape Canvas into physical 128x296 panel RAM in small strips,
// saving 4,736 bytes of DRAM compared to GxEPD2_BW full-buffer wrapper.
class EpdDriver : public hal::IDisplay {
public:
    explicit EpdDriver(BusManager& bus);

    void init() override;
    void flush(const uint8_t* framebuffer, uint16_t width, uint16_t height,
               hal::RefreshMode mode, const hal::Rect& dirty) override;
    void setInverted(bool inverted) override { inverted_ = inverted; }
    bool isInverted() const { return inverted_; }
    void powerOff() override;
    void hibernate() override;

private:
    void writeRotatedStrip(const uint8_t* fb, uint16_t fbW, uint16_t fbH,
                           int16_t physX, int16_t physY, int16_t physW, int16_t physH);
    void writePortrait180Strip(const uint8_t* fb,
                               int16_t physX, int16_t physY, int16_t physW, int16_t physH);

    BusManager& bus_;
    bool initialized_ = false;
    bool inverted_ = false;
};

}  // namespace drivers
