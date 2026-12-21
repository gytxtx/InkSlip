#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace services {

// Pairing PIN -> AuthToken exchange for TransferMode (pure C++17, zero heap).
// Entropy and time are injected by the platform layer. All times are uint32_t
// milliseconds compared by wrap-safe signed difference.
class AuthService {
public:
    static constexpr size_t kPinLen = 6u;
    static constexpr size_t kTokenLen = 16u;
    static constexpr size_t kTokenBufBytes = kTokenLen + 1u;
    static constexpr uint8_t kMaxFailures = 10u;
    static constexpr uint32_t kBaseBackoffMs = 1000u;
    static constexpr uint32_t kMaxBackoffMs = 60000u;

    using RandomFn = uint32_t (*)(void* ctx);

    enum class Result : uint8_t { kOk, kBadPin, kLockedOut, kBadFormat };

    // Starts a pairing session: new PIN, no token, no lockout.
    void begin(RandomFn rnd, void* ctx, uint32_t nowMs) {
        rnd_ = rnd;
        ctx_ = ctx;
        failures_ = 0u;
        hasLock_ = false;
        lockUntilMs_ = nowMs;
        hasToken_ = false;
        std::memset(token_, 0, sizeof(token_));
        generatePin();
    }

    // Ends the session and wipes secrets.
    void end() {
        std::memset(pin_, 0, sizeof(pin_));
        std::memset(token_, 0, sizeof(token_));
        hasToken_ = false;
        hasLock_ = false;
        failures_ = 0u;
        rnd_ = nullptr;
        ctx_ = nullptr;
    }

    bool active() const { return rnd_ != nullptr; }
    const char* pin() const { return pin_; }

    // tokenOut must hold kTokenBufBytes. Written only on kOk.
    Result authenticate(const char* pin, uint32_t nowMs, char* tokenOut) {
        if (!active() || !tokenOut) return Result::kBadFormat;
        if (isLocked(nowMs)) return Result::kLockedOut;  // does not consume an attempt
        if (!validPinFormat(pin)) return Result::kBadFormat;  // does not consume an attempt

        if (constantTimeEq(pin, pin_, kPinLen)) {
            failures_ = 0u;
            hasLock_ = false;
            generateToken();
            std::memcpy(tokenOut, token_, kTokenBufBytes);
            return Result::kOk;
        }

        ++failures_;
        if (failures_ >= kMaxFailures) {
            generatePin();  // old PIN is burned
            failures_ = 0u;
            lock(nowMs, kMaxBackoffMs);
        } else {
            uint32_t backoff = kBaseBackoffMs;
            for (uint8_t i = 1u; i < failures_ && backoff < kMaxBackoffMs; ++i) backoff <<= 1u;
            if (backoff > kMaxBackoffMs) backoff = kMaxBackoffMs;
            lock(nowMs, backoff);
        }
        return Result::kBadPin;
    }

    bool checkToken(const char* token) const {
        if (!hasToken_ || !token) return false;
        char padded[kTokenLen];
        size_t n = 0u;
        while (n < kTokenLen && token[n] != '\0') {
            padded[n] = token[n];
            ++n;
        }
        const bool exactLen = (n == kTokenLen) && token[n] == '\0';
        while (n < kTokenLen) padded[n++] = '\0';
        return constantTimeEq(padded, token_, kTokenLen) && exactLen;
    }

    uint32_t retryAfterMs(uint32_t nowMs) const {
        if (!isLocked(nowMs)) return 0u;
        return lockUntilMs_ - nowMs;
    }

    bool isLocked(uint32_t nowMs) const {
        return hasLock_ && static_cast<int32_t>(lockUntilMs_ - nowMs) > 0;
    }

private:
    static bool validPinFormat(const char* pin) {
        if (!pin) return false;
        for (size_t i = 0; i < kPinLen; ++i) {
            if (pin[i] < '0' || pin[i] > '9') return false;
        }
        return pin[kPinLen] == '\0';
    }

    static bool constantTimeEq(const char* a, const char* b, size_t n) {
        uint8_t diff = 0u;
        for (size_t i = 0; i < n; ++i) {
            diff = static_cast<uint8_t>(diff | (static_cast<uint8_t>(a[i]) ^ static_cast<uint8_t>(b[i])));
        }
        return diff == 0u;
    }

    void lock(uint32_t nowMs, uint32_t backoffMs) {
        hasLock_ = true;
        lockUntilMs_ = nowMs + backoffMs;
    }

    void generatePin() {
        uint32_t v = rnd_(ctx_) % 1000000u;
        for (size_t i = kPinLen; i > 0u; --i) {
            pin_[i - 1u] = static_cast<char>('0' + (v % 10u));
            v /= 10u;
        }
        pin_[kPinLen] = '\0';
    }

    void generateToken() {
        static const char kHex[] = "0123456789abcdef";
        size_t o = 0u;
        for (int word = 0; word < 2; ++word) {
            uint32_t v = rnd_(ctx_);
            for (int i = 0; i < 8; ++i) {
                token_[o++] = kHex[(v >> 28u) & 0xFu];
                v <<= 4u;
            }
        }
        token_[kTokenLen] = '\0';
        hasToken_ = true;
    }

    RandomFn rnd_ = nullptr;
    void* ctx_ = nullptr;
    uint32_t lockUntilMs_ = 0u;
    uint8_t failures_ = 0u;
    bool hasLock_ = false;
    bool hasToken_ = false;
    char pin_[kPinLen + 1u] = {};
    char token_[kTokenBufBytes] = {};
};

}  // namespace services
