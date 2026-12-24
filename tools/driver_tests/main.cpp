#include <cassert>
#include <cstdio>
#include <cstring>
#include "ESP8266WiFi.h"
#include "net/wifi_manager.h"
#include "SPI.h"
#include "Wire.h"
#include "SDFS.h"
#include "SdFat.h"
#include "canvas.h"
#include "drivers/input_driver.h"
#include "drivers/sensor_driver.h"
#include "drivers/vfs_sd.h"
#include "mount_table.h"
#include "panels/panel_il3820.h"
#include "platform/platform_hal.h"

namespace platform {
void stopNetwork() { WiFi.disconnect(false); }
uint32_t randomU32() { return 42; }
uint32_t millisNow() { return now; }
void delayMs(uint32_t ms) { delay(ms); }
void yieldCpu() {}
void spiBegin(int8_t, int8_t, int8_t, int8_t) {}
void spiEnd() {}
void i2cBegin(int8_t, int8_t, uint32_t) {}
void i2cSetClock(uint32_t) {}
void i2cEnd() {}
bool i2cBusReady() { return true; }
float readBatteryVolts() { return 4; }
uint32_t freeHeapBytes() { return 0; }
}  // namespace platform

void testKeys() {
    for (int pin : {3, 5}) {
        drivers::BusManager bus;
        bus.init();
        drivers::InputDriver keys(bus);
        bool down;
        for (unsigned i = 0; i < 10; ++i) {
            held[3] = i % 2;
            held[5] = !held[3];
            assert(keys.poll(i * 10, down) == core::Action::kNone);
            assert(!keys.lockedRightPin() && modes[5] == INPUT_PULLUP);
        }
        held[3] = held[5] = true;
        keys.poll(100, down);
        keys.poll(130, down);
        assert(!keys.lockedRightPin());
        held[3] = held[5] = false;
        held[pin] = true;
        keys.poll(140, down);
        keys.poll(164, down);
        assert(!keys.lockedRightPin());
        keys.poll(165, down);
        assert(keys.lockedRightPin() == pin);
        assert(modes[5] == (pin == 5 ? INPUT_PULLUP : OUTPUT));
        held[pin] = false;
        keys.poll(220, down);
        assert(keys.poll(245, down) == core::Action::kNext);
    }
}

void testRtc() {
    drivers::BusManager bus;
    bus.init();
    drivers::SensorDriver sensor(bus);
    telemetry::DateTime utc{2026, 12, 20, 10, 25, 12}, result{};
    Wire.regs[14] = 2;
    Wire.regs[15] = 1;
    Wire.regs[13] = 0xff;
    for (int i = 0; i < 7; ++i) {
        utc.day = 20 + i;
        assert(sensor.writeRtcUtc(utc));
        assert(Wire.regs[3] == (1 << i) && Wire.regs[13] == 0 && Wire.regs[15] == 0x40);
        assert(sensor.readRtcUtc(result) && result.seconds() == utc.seconds());
    }
    Wire.regs[15] |= 1;
    assert(!sensor.readRtcUtc(result));
    Wire.regs[15] = 0x40;
    Wire.regs[1] = 0x1a;
    assert(!sensor.readRtcUtc(result));
    Wire.corruptWrite = true;
    assert(!sensor.writeRtcUtc(utc));
    Wire.corruptWrite = false;
    assert(sensor.writeRtcUtc(utc));
    Wire.regs[7] = 0;
    assert(!sensor.readRtcUtc(result));
    Wire.regs[7] = 0xd7;
    Wire.regs[14] = 2;
    assert(!sensor.readRtcUtc(result));
    assert(telemetry::shtCrc(0xbe, 0xef) == 0x92);
    assert(bus.mode() == drivers::BusMode::kIdle);
}

void testPanel() {
    drivers::BusManager bus;
    bus.init();
    panels::PanelIl3820 panel(bus);
    uint8_t fb[4736];
    gfx::Canvas canvas(fb, 296, 128);
    for (bool portrait : {false, true}) {
        canvas.setPortrait(portrait);
        for (int x : {0, 9, canvas.width() - 1}) {
            for (int y : {0, 18, canvas.height() - 1}) {
                canvas.clear(true);
                canvas.setPixel(x, y);
                assert(panel.flush(fb, 296, 128, portrait, core::RefreshMode::kFullClean, canvas.bounds()));
                const int px = portrait ? 127 - x : y;
                const int py = portrait ? 295 - y : 295 - x;
                std::vector<uint8_t> expected(4736, 0xff);
                expected[py * 16 + px / 8] ^= 0x80 >> (px % 8);
                assert(SPI.ram == expected);
                SPI.ram.clear();
                assert(panel.pollComplete() && SPI.ram == expected);
                assert(panel.flush(fb, 296, 128, portrait, core::RefreshMode::kPartialRect,
                                   {int16_t(x), int16_t(y), 1, 1}));
                if (!portrait) expected = {expected[py * 16 + px / 8]};
                assert(SPI.ram == expected);
                assert(panel.pollComplete() && SPI.ram == expected);
            }
        }
    }
    assert(SPI.border == 0x33);
    canvas.clear(true);
    panel.setInverted(true);
    assert(panel.flush(fb, 296, 128, false, core::RefreshMode::kPartialRect, {0,0,8,8}));
    assert(SPI.border == 0x30 && SPI.ram == std::vector<uint8_t>(4736, 0));
    panel.setInverted(false);
    SPI.ram.clear();
    assert(panel.pollComplete() && SPI.ram == std::vector<uint8_t>(4736, 0));
    assert(panel.flush(fb, 296, 128, false, core::RefreshMode::kPartialRect, {0,0,8,8}));
    assert(SPI.border == 0x33 && SPI.ram == std::vector<uint8_t>(4736, 0xff));
    assert(panel.pollComplete());
    held[0] = true;
    assert(!bus.waitSharedKeysReleased(50));
    assert(panel.hibernate().code == core::ErrorCode::kBusy && SPI.command != 0x10);
    held[0] = false;
    busy = true;
    assert(panel.hibernate().code == core::ErrorCode::kTimeout && SPI.command != 0x10);
    busy = false;
    assert(panel.init());
    assert(panel.flush(fb, 296, 128, true, core::RefreshMode::kFullClean, canvas.bounds()));
    assert(panel.hibernate().ok() && SPI.command == 0x10);
    assert(SPI.data.size() == 1 && SPI.data.front() == 1);
    assert(bus.mode() == drivers::BusMode::kIdle);
}

void testStorage() {
    drivers::BusManager bus;
    bus.init();
    drivers::VfsSd sd(bus);
    vfs::MountTable vfs;
    assert(sd.configure(vfs, true, board::kSdFreqHighHz, true));
    assert(sd.tableState() == core::SdTableState::kReady);
    assert(sd.partitionCount() == 1u && sd.anyMounted() && sd.isMounted());
    core::PartitionInfo info{};
    assert(sd.partitionAt(0, info) && info.number == 1u);
    assert(std::strcmp(info.path, "/mnt/mmcblk0p1") == 0);
    assert(std::strcmp(info.label, "TESTVOL") == 0);
    assert(info.state == core::PartitionState::kMounted && info.totalBytes == 1000u * 512u);
    assert(info.freeBytes == 0u);
    assert(FatVolume::freeClusterCountCalls == 0u);  // Mounting must not scan the FAT table.
    assert(vfs.isMounted("/mnt/mmcblk0p1"));
    const uint32_t initialVolumeBegins = FatVolume::beginCalls;
    sd.refresh();
    assert(FatVolume::beginCalls == initialVolumeBegins);
    assert(sd.anyMounted());

    // Free-space statistics are computed lazily once and cached until a mutation.
    sd.refreshStorageStats();
    assert(FatVolume::freeClusterCountCalls == 1u);
    assert(sd.partitionAt(0, info) && info.freeBytes == 500u * 512u);
    sd.refreshStorageStats();
    assert(FatVolume::freeClusterCountCalls == 1u);
    const core::StorageStats stats = vfs.storageStats("/mnt/mmcblk0p1");
    assert(stats.mounted && stats.totalBytes == 1000u * 512u &&
           stats.usedBytes == 500u * 512u);
    assert(FatVolume::freeClusterCountCalls == 1u);

    // A shared key may deny a configuration change. Retry the same requested
    // frequency after release instead of treating the denied request as applied.
    held[5] = true;
    assert(!sd.configure(vfs, true, board::kSdFreqMidHz, true));
    assert(SdSpiConfig::lastFrequencyHz == board::kSdFreqHighHz);
    held[5] = false;
    assert(sd.configure(vfs, true, board::kSdFreqMidHz, true));
    assert(SdSpiConfig::lastFrequencyHz == board::kSdFreqMidHz);
    assert(sd.anyMounted());

    const char* vpath = "/mnt/mmcblk0p1/book";
    const char* rel = "/book";
    files[rel] = "original";
    uint8_t buf[16] = {1};
    assert(vfs.readAt(vpath, 0, buf, sizeof(buf)) == 8u && sd.isMounted());
    assert(std::memcmp(buf, "original", 8u) == 0);
    assert(!vfs.openWriteStream(vpath));
    sd.setReadOnly(false);
    for (bool commit : {false, true}) {
        auto* stream = vfs.openWriteStream(vpath);
        assert(stream && stream->write(buf, sizeof(buf)));
        held[5] = true;
        if (commit) assert(!stream->commit());
        else stream->abort();
        assert(FatFile::handles == 1 && !vfs.openWriteStream(vpath));
        held[5] = false;
        sd.retryPendingAbort();
        assert(FatFile::handles == 0 && files.size() == 1 && files.at(rel) == "original");
    }
    auto* cancelled = vfs.openWriteStream(vpath);
    assert(cancelled);
    SDFS.failRemove = true;
    cancelled->abort();
    assert(files.count("/book.part") && !FatFile::handles);
    SDFS.failRemove = false;
    sd.retryPendingAbort();
    assert(!files.count("/book.part"));
    auto* blocked = vfs.openWriteStream(vpath);
    assert(blocked);
    held[5] = true;
    sd.setReadOnly(true);
    held[5] = false;
    sd.retryPendingAbort();
    assert(files.count("/book.part") && sd.isReadOnly());
    sd.setReadOnly(false);
    sd.retryPendingAbort();
    assert(!files.count("/book.part") && !FatFile::handles);
    for (bool* fault : {&FatFile::full, &FatFile::failSync, &FatFile::failClose, &SDFS.failPublish}) {
        *fault = true;
        assert(!vfs.writeAll(vpath, buf, sizeof(buf)));
        assert(files.size() == 1 && files.at(rel) == "original" && !FatFile::handles);
        *fault = false;
    }
    for (auto name : {"/book.part", "/book.old"}) {
        files[name] = "other";
        assert(!vfs.writeAll(vpath, buf, sizeof(buf)));
        assert(files.at(name) == "other" && files.at(rel) == "original");
        files.erase(name);
    }
    SDFS.failPublish = SDFS.failRollback = true;
    assert(!vfs.writeAll(vpath, buf, sizeof(buf)));
    assert(files.size() == 1 && files.at("/book.old") == "original");
    SDFS.failPublish = SDFS.failRollback = false;
    assert(SDFS.rename("/book.old", rel));
    assert(vfs.writeAll(vpath, buf, sizeof(buf)));
    assert(files.size() == 1 && files.at(rel).size() == sizeof(buf));
    // Writes invalidate cached free stats without rescanning FAT on commit.
    assert(FatVolume::freeClusterCountCalls == 1u);
    sd.refreshStorageStats();
    assert(FatVolume::freeClusterCountCalls == 2u);
    sd.refreshStorageStats();
    assert(FatVolume::freeClusterCountCalls == 2u);
    SPI.present = false;
    assert(vfs.readAt(vpath, 0, buf, sizeof(buf)) == 0 && !sd.anyMounted());
    assert(bus.mode() == drivers::BusMode::kIdle);
    SPI.present = true;
    sd.refresh();
    assert(sd.tableState() == core::SdTableState::kReady && sd.anyMounted());
    sd.refresh();
    assert(sd.anyMounted());
    assert(sd.end() && !sd.anyMounted());
}

void testStaDisconnect() {
    using Mode = net::WifiManager::Mode;
    net::WifiManager manager;
    constexpr uint32_t start = UINT32_MAX - 100;
    manager.start("test", "", start);
    WiFi.connected = true;
    assert(manager.tick(start) && manager.mode() == Mode::kSta);
    assert(std::strcmp(manager.ip(), "192.168.1.42") == 0);
    WiFi.connected = false;
    assert(manager.tick(start + 1) && manager.mode() == Mode::kStaConnecting);
    assert(!manager.ip()[0]);
    WiFi.connected = true;
    assert(manager.tick(start + 2) && manager.mode() == Mode::kSta);
    WiFi.connected = false;
    assert(manager.tick(start + 3));
    const uint32_t deadline = start + 3 + net::WifiManager::kStaTimeoutMs;
    assert(!manager.tick(deadline - 1));
    assert(manager.tick(deadline) && manager.mode() == Mode::kAp);
    assert(std::strcmp(manager.ip(), "192.168.4.1") == 0);
    manager.stop();
    assert(manager.mode() == Mode::kOff && !manager.ip()[0]);
    WiFi.apAvailable = false;
    manager.start("test", "", 0);
    assert(manager.tick(net::WifiManager::kStaTimeoutMs) && manager.mode() == Mode::kOff);
}

int main() {
    testStaDisconnect();
    testKeys();
    testRtc();
    testPanel();
    testStorage();
    std::puts("PASS keys, RTC, panel, SD, Wi-Fi");
}
