#pragma once

#include <cstdint>

namespace telemetry {

// UTC everywhere except display formatting and the legacy A7 read adapter.
struct DateTime {
    uint16_t year = 0;
    uint8_t month = 0, day = 0, hour = 0, minute = 0, second = 0;

    bool valid() const;
    uint32_t seconds() const;  // Since 2020-01-01 UTC, valid dates only.
    uint8_t weekday() const;   // Sunday = 0.
    static DateTime fromSeconds(uint32_t seconds);
};

bool parseDateTime(const char* const fields[6], DateTime& out);
constexpr int kMinOffset = -12 * 60, kMaxOffset = 14 * 60;
constexpr bool validOffset(int minutes) {
    return minutes >= kMinOffset && minutes <= kMaxOffset && minutes % 15 == 0;
}
DateTime shifted(DateTime date, int minutes);
bool parseOffset(const char* text, int16_t& result);

struct ClockText {
    char time[8] = "--:--";
    char date[24] = "----/--/--";
    bool update(DateTime utc, int offsetMinutes, const char* weekdayLabel = nullptr);
};

enum class RtcStatus : uint8_t { Ok, Io, LostPower, Stopped, Invalid };
inline constexpr uint8_t kUtcMarker = 0xD7;  // BL/RX-8025T RAM register 7

struct RtcSample {
    DateTime time{};
    RtcStatus status = RtcStatus::Io;
};

// Full 16-byte snapshot. Direct reads on older boards may start at register 8.
RtcSample decodeRtc(const uint8_t (&frame)[16], uint8_t offset);
void encodeRtc(const DateTime& date, uint8_t (&frame)[8]);
bool matchesWrite(const DateTime& expected, const RtcSample& actual);

class Clock {
public:
    void advance(uint32_t nowMs);
    void observe(const RtcSample& sample, uint32_t nowMs);
    void sync(const DateTime& date, bool rtcVerified, uint32_t nowMs);
    bool valid() const { return valid_; }
    bool onRtc() const { return onRtc_; }
    DateTime now() const { return valid_ ? DateTime::fromSeconds(seconds_) : DateTime{}; }

private:
    uint32_t seconds_ = 0;
    uint32_t tickMs_ = 0;
    bool valid_ = false;
    bool onRtc_ = false;
    bool verifyRecovery_ = false;
};

struct IndoorEnv {
    float tempC = 0;
    float humiPct = 0;
    bool valid = false;
};

uint8_t shtCrc(uint8_t msb, uint8_t lsb);
IndoorEnv decodeSht(const uint8_t (&frame)[6]);

class BatteryFilter {
public:
    // Publish once per three valid samples. A disconnected divider breaks a batch.
    bool add(float volts, float& average);
private:
    float sum_ = 0;
    uint8_t count_ = 0;
};

}  // namespace telemetry
