#include "telemetry.h"
#include <cstdio>
#include <cstring>

namespace telemetry {
namespace {
constexpr uint32_t kDay = 86400;
constexpr uint32_t kEnd = (80u * 365u + 20u) * kDay;

uint8_t monthLength(uint16_t year, uint8_t month) {
    static constexpr uint8_t lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    return month == 2 && year % 4 == 0 ? 29 : lengths[month - 1];
}

uint8_t bcd(uint8_t v) { return (v / 10) * 16 + v % 10; }
uint8_t decimal(uint8_t v) {
    return v > 0x99 || (v & 15) > 9 ? 255 : (v >> 4) * 10 + (v & 15);
}
}  // namespace

bool DateTime::valid() const {
    return year >= 2020 && year <= 2099 && month >= 1 && month <= 12 &&
           day >= 1 && day <= monthLength(year, month) &&
           hour < 24 && minute < 60 && second < 60;
}

uint32_t DateTime::seconds() const {
    const uint32_t years = year - 2020;
    uint32_t days = years * 365 + (years + 3) / 4 + day - 1;
    for (uint8_t m = 1; m < month; ++m) days += monthLength(year, m);
    return days * kDay + hour * 3600u + minute * 60u + second;
}

uint8_t DateTime::weekday() const {
    // Gregorian weekday, including the display dates outside the RTC year range.
    static constexpr uint8_t offsets[] = {0,3,2,5,0,3,5,1,4,6,2,4};
    if (month < 1 || month > 12) return 0;
    const int y = year - (month < 3);
    return (y + y / 4 - y / 100 + y / 400 + offsets[month - 1] + day) % 7;
}

DateTime DateTime::fromSeconds(uint32_t s) {
    if (s >= kEnd) return {};
    uint32_t days = s / kDay;
    uint16_t y = 2020 + (days / 1461) * 4;
    days %= 1461;
    while (days >= (y % 4 == 0 ? 366u : 365u)) {
        days -= y % 4 == 0 ? 366 : 365;
        ++y;
    }
    uint8_t m = 1;
    while (days >= monthLength(y, m)) {
        days -= monthLength(y, m);
        ++m;
    }
    return {y, m, static_cast<uint8_t>(days + 1), static_cast<uint8_t>(s / 3600 % 24),
            static_cast<uint8_t>(s / 60 % 60), static_cast<uint8_t>(s % 60)};
}

bool parseDateTime(const char* const fields[6], DateTime& out) {
    uint16_t values[6]{};
    for (unsigned i = 0; i < 6; ++i) {
        const char* p = fields[i];
        if (!p || !*p) return false;
        for (; *p; ++p) {
            if (*p < '0' || *p > '9') return false;
            values[i] = values[i] * 10 + (*p - '0');
            if (values[i] > (i == 0 ? 2099 : 99)) return false;
        }
    }
    out = {values[0], static_cast<uint8_t>(values[1]), static_cast<uint8_t>(values[2]),
           static_cast<uint8_t>(values[3]), static_cast<uint8_t>(values[4]),
           static_cast<uint8_t>(values[5])};
    return out.valid();
}

DateTime shifted(DateTime date, int minutes) {
    if (!date.valid() || minutes < kMinOffset || minutes > kMaxOffset) return {};
    int t = date.hour * 60 + date.minute + minutes;
    if (t < 0) {
        t += 1440;
        if (--date.day == 0) {
            if (--date.month == 0) {
                date.month = 12;
                --date.year;
            }
            date.day = monthLength(date.year, date.month);
        }
    } else if (t >= 1440) {
        t -= 1440;
        if (++date.day > monthLength(date.year, date.month)) {
            date.day = 1;
            if (++date.month > 12) {
                date.month = 1;
                ++date.year;
            }
        }
    }
    date.hour = t / 60;
    date.minute = t % 60;
    return date;
}

bool ClockText::update(DateTime utc, int offsetMinutes, const char* weekdayLabel) {
    ClockText next;
    if (utc.valid() && validOffset(offsetMinutes)) {
        static const char* const days[] = {"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
        const auto local = shifted(utc, offsetMinutes);
        const char* wd = (weekdayLabel && weekdayLabel[0] != '\0')
                             ? weekdayLabel
                             : days[local.weekday()];
        std::snprintf(next.time, sizeof(next.time), "%02u:%02u", local.hour, local.minute);
        std::snprintf(next.date, sizeof(next.date), "%04u-%02u-%02u %s",
                      local.year, local.month, local.day, wd);
    }
    if (!std::strcmp(time, next.time) && !std::strcmp(date, next.date)) return false;
    *this = next;
    return true;
}

bool parseOffset(const char* text, int16_t& result) {
    if (!text) return false;
    const bool negative = *text == '-';
    if (negative || *text == '+') ++text;
    if (!*text) return false;
    int minutes = 0;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return false;
        minutes = minutes * 10 + (*text - '0');
        if (minutes > kMaxOffset) return false;
    }
    if (negative) minutes = -minutes;
    if (!validOffset(minutes)) return false;
    result = minutes;
    return true;
}

RtcSample decodeRtc(const uint8_t (&frame)[16], uint8_t offset) {
    if (offset != 0 && offset != 8) return {{}, RtcStatus::Invalid};
    const uint8_t* t = frame + offset;
    const uint8_t* aux = frame + (8 - offset);
    // Older drivers may write zero to WEEK. Derive it from the calendar.
    DateTime date{static_cast<uint16_t>(2000 + decimal(t[6])), decimal(t[5]),
                  decimal(t[4]), decimal(t[2]), decimal(t[1]), decimal(t[0])};
    // Unmarked A7 / v1 clocks were normally written in China standard time.
    if (t[7] != kUtcMarker) date = shifted(date, -480);
    if (aux[6] & 0x02) return {date, RtcStatus::LostPower}; // VLF, not VDET
    if (aux[7] & 0x01) return {date, RtcStatus::Stopped};   // RESET
    return {date, date.valid() ? RtcStatus::Ok : RtcStatus::Invalid};
}

void encodeRtc(const DateTime& d, uint8_t (&frame)[8]) {
    frame[0] = bcd(d.second);
    frame[1] = bcd(d.minute);
    frame[2] = bcd(d.hour);
    frame[3] = 1u << d.weekday();
    frame[4] = bcd(d.day);
    frame[5] = bcd(d.month);
    frame[6] = bcd(d.year - 2000);
    frame[7] = kUtcMarker;
}

bool matchesWrite(const DateTime& expected, const RtcSample& actual) {
    return expected.valid() && actual.status == RtcStatus::Ok && actual.time.valid() &&
           actual.time.seconds() - expected.seconds() <= 1u;
}

void Clock::advance(uint32_t nowMs) {
    // A manual sync may finish after the current loop sampled nowMs. Ignore
    // that stale tick while still accepting a real millis() rollover.
    if (!valid_ || static_cast<int32_t>(nowMs - tickMs_) < 0) return;
    const uint32_t delta = (nowMs - tickMs_) / 1000u;
    tickMs_ += delta * 1000u; // Keep fractional seconds across ticks and millis() rollover.
    seconds_ += delta;
    if (seconds_ >= kEnd) valid_ = onRtc_ = false;
}

void Clock::sync(const DateTime& date, bool rtcVerified, uint32_t nowMs) {
    if (!date.valid()) return;
    seconds_ = date.seconds();
    tickMs_ = nowMs;
    valid_ = true;
    onRtc_ = rtcVerified;
    verifyRecovery_ = !rtcVerified;
}

void Clock::observe(const RtcSample& sample, uint32_t nowMs) {
    advance(nowMs);
    if (sample.status != RtcStatus::Ok || !sample.time.valid()) {
        onRtc_ = false;
        return;
    }
    const uint32_t rtc = sample.time.seconds();
    if (valid_) {
        // A stale RTC must never undo a Web/NTP sync or freeze a running clock.
        const uint32_t gap = rtc > seconds_ ? rtc - seconds_ : seconds_ - rtc;
        if (gap > (verifyRecovery_ ? 2u : 5u)) {
            onRtc_ = false;
            return;
        }
        if (rtc == seconds_) {
            onRtc_ = true;
            verifyRecovery_ = false;
            return;
        }
    }
    sync(sample.time, true, nowMs);
}

uint8_t shtCrc(uint8_t msb, uint8_t lsb) {
    uint8_t crc = 0xFF;
    const uint8_t bytes[] = {msb, lsb};
    for (uint8_t b : bytes) {
        crc ^= b;
        for (unsigned i = 0; i < 8; ++i)
            crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : crc << 1;
    }
    return crc;
}

IndoorEnv decodeSht(const uint8_t (&b)[6]) {
    if (shtCrc(b[0], b[1]) != b[2] || shtCrc(b[3], b[4]) != b[5]) return {};
    const uint16_t t = (b[0] << 8) | b[1];
    const uint16_t h = (b[3] << 8) | b[4];
    return {-45.0f + 175.0f * t / 65535.0f, 100.0f * h / 65535.0f, true};
}

bool BatteryFilter::add(float volts, float& average) {
    if (volts > 0.5f) {
        sum_ += volts;
        if (++count_ < 3) return false;
        average = sum_ / 3;
    }
    sum_ = 0;
    count_ = 0;
    return volts > 0.5f;
}

}  // namespace telemetry
