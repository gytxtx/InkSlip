#pragma once

#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>

namespace core {

// Machine-readable core error codes decoupled from localized UI strings (ADR-0015).
enum class ErrorCode : uint8_t {
    kOk = 0,
    kInvalidArgument = 1,
    kNotFound = 2,
    kIoError = 3,
    kNoSpace = 4,
    kCorrupted = 5,
    kBusy = 6,
    kTimeout = 7,
    kUnsupported = 8,
    kResourceExhausted = 9,
    kCancelled = 10,
};

// Classification governing recovery policy (ADR-0015).
enum class ErrorSeverity : uint8_t {
    kNone = 0,
    kRecoverable = 1,         // Transient or locally recoverable; device remains operable.
    kUserActionRequired = 2,  // Requires user intervention (free space, re-insert SD, upload font).
    kFatal = 3,               // Unrecoverable hardware/invariant fault; fail safe or reboot.
};

constexpr ErrorSeverity defaultSeverity(ErrorCode code) {
    switch (code) {
        case ErrorCode::kOk:
            return ErrorSeverity::kNone;
        case ErrorCode::kNoSpace:
        case ErrorCode::kNotFound:
        case ErrorCode::kCorrupted:
        case ErrorCode::kUnsupported:
            return ErrorSeverity::kUserActionRequired;
        case ErrorCode::kInvalidArgument:
        case ErrorCode::kIoError:
        case ErrorCode::kBusy:
        case ErrorCode::kTimeout:
        case ErrorCode::kResourceExhausted:
        case ErrorCode::kCancelled:
        default:
            return ErrorSeverity::kRecoverable;
    }
}

// Machine-readable ASCII identifier for diagnostics and REST API payloads (not UI copy).
constexpr const char* errorCodeTag(ErrorCode code) {
    switch (code) {
        case ErrorCode::kOk: return "ok";
        case ErrorCode::kInvalidArgument: return "invalid_argument";
        case ErrorCode::kNotFound: return "not_found";
        case ErrorCode::kIoError: return "io_error";
        case ErrorCode::kNoSpace: return "no_space";
        case ErrorCode::kCorrupted: return "corrupted";
        case ErrorCode::kBusy: return "busy";
        case ErrorCode::kTimeout: return "timeout";
        case ErrorCode::kUnsupported: return "unsupported";
        case ErrorCode::kResourceExhausted: return "resource_exhausted";
        case ErrorCode::kCancelled: return "cancelled";
        default: return "unknown";
    }
}

// Lightweight 4-byte zero-heap status value (.bss-safe when zero-initialized).
struct Status {
    ErrorCode code = ErrorCode::kOk;
    ErrorSeverity severity = ErrorSeverity::kNone;
    uint16_t detail = 0u;  // Optional subsystem-specific diagnostic code

    constexpr bool ok() const { return code == ErrorCode::kOk; }
    constexpr explicit operator bool() const { return ok(); }

    static constexpr Status Ok() { return {ErrorCode::kOk, ErrorSeverity::kNone, 0u}; }
    static constexpr Status Fail(ErrorCode c, uint16_t detailCode = 0u) {
        return {c, defaultSeverity(c), detailCode};
    }
    static constexpr Status Fail(ErrorCode c, ErrorSeverity sev, uint16_t detailCode = 0u) {
        return {c, sev, detailCode};
    }
};

static_assert(sizeof(Status) == 4u, "core::Status must remain compact (4 bytes)");
static_assert(std::is_trivially_copyable<Status>::value, "core::Status must be trivially copyable");

// Zero-heap, exception-free Result<T> container for fallible operations returning values.
template <typename T>
class Result {
public:
    Result(const T& value) : status_(Status::Ok()), hasValue_(true) {
        new (storage_) T(value);
    }
    Result(T&& value) : status_(Status::Ok()), hasValue_(true) {
        new (storage_) T(std::move(value));
    }
    Result(Status err) : status_(err.ok() ? Status::Fail(ErrorCode::kInvalidArgument) : err), hasValue_(false) {}
    Result(ErrorCode code, uint16_t detail = 0u) : Result(Status::Fail(code, detail)) {}

    Result(const Result& other) : status_(other.status_), hasValue_(other.hasValue_) {
        if (hasValue_) new (storage_) T(*other.ptr());
    }
    Result(Result&& other) noexcept(std::is_nothrow_move_constructible<T>::value)
        : status_(other.status_), hasValue_(other.hasValue_) {
        if (hasValue_) new (storage_) T(std::move(*other.ptr()));
    }
    ~Result() {
        if (hasValue_) ptr()->~T();
    }

    Result& operator=(const Result&) = delete;
    Result& operator=(Result&&) = delete;

    bool ok() const { return hasValue_ && status_.ok(); }
    explicit operator bool() const { return ok(); }
    Status status() const { return status_; }
    ErrorCode error() const { return status_.code; }

    const T& value() const { return *ptr(); }
    T& value() { return *ptr(); }

    T valueOr(const T& fallback) const { return ok() ? *ptr() : fallback; }

private:
    T* ptr() { return reinterpret_cast<T*>(storage_); }
    const T* ptr() const { return reinterpret_cast<const T*>(storage_); }

    alignas(T) uint8_t storage_[sizeof(T)];
    Status status_;
    bool hasValue_;
};

}  // namespace core
