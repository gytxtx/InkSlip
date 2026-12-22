#pragma once

#include "drivers/bus_manager.h"
#include "interfaces.h"

namespace panels {

// Pure MIT in-house IL3820 / SSD1608 e-paper driver for 2.9" 128x296 panels (ADR-0003).
// Encapsulates LUT waveforms, polarity-aware 0x3C border, rotation, 8px window alignment, and dual-RAM sync.
class PanelIl3820 final : public core::IPanel {
public:
    explicit PanelIl3820(drivers::BusManager& bus) : bus_(bus) {}

    uint32_t refreshHeap() const { return refreshHeap_; }
    uint32_t lastFlushMs() const { return lastFlushMs_; }
    uint32_t busyMs() const { return busyMs_; }
    uint32_t timeouts() const { return timeouts_; }
    bool init() override;
    bool flush(const uint8_t* framebuffer, uint16_t width, uint16_t height,
               bool portrait, core::RefreshMode mode, core::Rect dirty) override;
    bool isBusy() const override { return pending_; }
    bool pollComplete() override;
    bool consumeCompleteError() override;
    bool waitIdle(uint32_t timeoutMs = 4500u);
    void setInverted(bool inverted) override { requestedInverted_ = inverted; }
    void powerOff() override;
    core::Status hibernate() override;

private:
    bool resetHardware();
    bool waitBusy(uint32_t timeoutMs = 4000u);
    void sendCommand(uint8_t cmd);
    void sendData(uint8_t data);
    void sendDataPgm(const uint8_t* data, size_t len);
    void loadLut(bool partial);
    bool initController(bool partial);
    void setRamWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
    void writeRegion(const uint8_t* fb, uint16_t fbW, uint16_t fbH,
                     uint16_t physX, uint16_t physY, uint16_t physW, uint16_t physH);
    void startUpdate(bool partial);

    drivers::BusManager& bus_;
    uint32_t refreshHeap_ = 0;
    uint32_t lastFlushMs_ = 0;
    uint32_t busyMs_ = 0;
    uint32_t timeouts_ = 0;
    const uint8_t* pendingFb_ = nullptr;
    uint32_t pendingStartMs_ = 0;
    uint32_t pendingBusyStartMs_ = 0;
    uint16_t pendingW_ = 0;
    uint16_t pendingH_ = 0;
    uint16_t pendingPx_ = 0;
    uint16_t pendingPy_ = 0;
    uint16_t pendingPw_ = 0;
    uint16_t pendingPh_ = 0;
    bool pending_ = false;
    bool completeError_ = false;
    bool initialized_ = false;
    bool requestedInverted_ = false;
    bool inverted_ = false; // Latched until pollComplete mirrors the submitted pixels.
    bool lastPartial_ = false;
};

}  // namespace panels
