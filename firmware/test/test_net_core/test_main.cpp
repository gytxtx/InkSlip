#include <unity.h>

#include <cstring>

#include "api_codecs.h"
#include "auth_service.h"
#include "captive_portal_policy.h"
#include "chunked_json_writer.h"
#include "json_extract.h"
#include "request_policy.h"

using namespace services;

namespace {

struct Rng {
    uint32_t values[8] = {123456u, 0xA1B2C3D4u, 0x0F0E0D0Cu, 7u, 999999u, 42u, 1u, 2u};
    size_t idx = 0;
};
uint32_t nextRand(void* ctx) {
    auto* r = static_cast<Rng*>(ctx);
    return r->values[r->idx++ % 8u];
}

char gOut[2048];
size_t gOutLen = 0;
size_t gSinkCalls = 0;
size_t gFailAfter = 0;  // 0 = never fail

bool captureSink(void*, const char* d, size_t n) {
    ++gSinkCalls;
    if (gFailAfter != 0u && gSinkCalls >= gFailAfter) return false;
    std::memcpy(gOut + gOutLen, d, n);
    gOutLen += n;
    gOut[gOutLen] = '\0';
    return true;
}

}  // namespace

void setUp() {
    gOutLen = 0;
    gOut[0] = '\0';
    gSinkCalls = 0;
    gFailAfter = 0;
}
void tearDown() {}

// ---- AuthService ----

void test_auth_pin_format_and_success_issues_token() {
    Rng rng;
    AuthService a;
    a.begin(nextRand, &rng, 0u);
    TEST_ASSERT_EQUAL_STRING("123456", a.pin());
    char tok[AuthService::kTokenBufBytes] = {};
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kOk),
                      static_cast<int>(a.authenticate("123456", 10u, tok)));
    TEST_ASSERT_EQUAL(16, static_cast<int>(std::strlen(tok)));
    TEST_ASSERT_TRUE(a.checkToken(tok));
    TEST_ASSERT_FALSE(a.checkToken("0000000000000000"));
    TEST_ASSERT_FALSE(a.checkToken(nullptr));
    char longer[24];
    std::snprintf(longer, sizeof(longer), "%sX", tok);
    TEST_ASSERT_FALSE(a.checkToken(longer));
    TEST_ASSERT_FALSE(a.checkToken("abc"));
}

void test_auth_small_pin_is_zero_padded() {
    Rng rng;
    rng.values[0] = 42u;
    AuthService a;
    a.begin(nextRand, &rng, 0u);
    TEST_ASSERT_EQUAL_STRING("000042", a.pin());
}

void test_auth_bad_format_does_not_consume_attempt() {
    Rng rng;
    AuthService a;
    a.begin(nextRand, &rng, 0u);
    char tok[AuthService::kTokenBufBytes];
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kBadFormat),
                      static_cast<int>(a.authenticate("12345", 0u, tok)));
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kBadFormat),
                      static_cast<int>(a.authenticate("12345a", 0u, tok)));
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kBadFormat),
                      static_cast<int>(a.authenticate(nullptr, 0u, tok)));
    TEST_ASSERT_FALSE(a.isLocked(0u));
}

void test_auth_backoff_doubles_and_locked_attempts_are_free() {
    Rng rng;
    AuthService a;
    a.begin(nextRand, &rng, 0u);
    char tok[AuthService::kTokenBufBytes];
    uint32_t now = 0u;
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kBadPin),
                      static_cast<int>(a.authenticate("000000", now, tok)));
    TEST_ASSERT_EQUAL_UINT32(1000u, a.retryAfterMs(now));
    // During lockout even the right PIN is refused and no failure is counted.
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kLockedOut),
                      static_cast<int>(a.authenticate("123456", now + 500u, tok)));
    now += 1000u;
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kBadPin),
                      static_cast<int>(a.authenticate("000000", now, tok)));
    TEST_ASSERT_EQUAL_UINT32(2000u, a.retryAfterMs(now));
    now += 2000u;
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kBadPin),
                      static_cast<int>(a.authenticate("000000", now, tok)));
    TEST_ASSERT_EQUAL_UINT32(4000u, a.retryAfterMs(now));
    now += 4000u;
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kOk),
                      static_cast<int>(a.authenticate("123456", now, tok)));
    TEST_ASSERT_FALSE(a.isLocked(now));
}

void test_auth_backoff_caps_and_pin_regenerates_after_threshold() {
    Rng rng;
    AuthService a;
    a.begin(nextRand, &rng, 0u);
    char tok[AuthService::kTokenBufBytes];
    uint32_t now = 0u;
    uint32_t maxSeen = 0u;
    for (uint8_t i = 0; i < AuthService::kMaxFailures - 1u; ++i) {
        a.authenticate("000000", now, tok);
        const uint32_t r = a.retryAfterMs(now);
        if (r > maxSeen) maxSeen = r;
        TEST_ASSERT_TRUE(r <= AuthService::kMaxBackoffMs);
        now += r;
    }
    TEST_ASSERT_EQUAL_STRING("123456", a.pin());
    a.authenticate("000000", now, tok);  // 10th failure burns the PIN
    TEST_ASSERT_EQUAL_UINT32(AuthService::kMaxBackoffMs, a.retryAfterMs(now));
    TEST_ASSERT_TRUE(maxSeen >= 32000u);
    TEST_ASSERT_TRUE(std::strcmp(a.pin(), "123456") != 0);
    now += AuthService::kMaxBackoffMs;
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kBadPin),
                      static_cast<int>(a.authenticate("123456", now, tok)));
}

void test_auth_lockout_is_wrap_safe() {
    Rng rng;
    AuthService a;
    const uint32_t start = 0xFFFFFF00u;
    a.begin(nextRand, &rng, start);
    char tok[AuthService::kTokenBufBytes];
    a.authenticate("000000", start, tok);
    TEST_ASSERT_TRUE(a.isLocked(start + 10u));
    TEST_ASSERT_EQUAL_UINT32(990u, a.retryAfterMs(start + 10u));  // lock spans the wrap point
    TEST_ASSERT_FALSE(a.isLocked(start + 1000u));
}

void test_auth_reauth_rotates_token_and_end_wipes() {
    Rng rng;
    AuthService a;
    a.begin(nextRand, &rng, 0u);
    char t1[AuthService::kTokenBufBytes];
    char t2[AuthService::kTokenBufBytes];
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kOk),
                      static_cast<int>(a.authenticate("123456", 0u, t1)));
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kOk),
                      static_cast<int>(a.authenticate("123456", 1u, t2)));
    TEST_ASSERT_TRUE(std::strcmp(t1, t2) != 0);
    TEST_ASSERT_FALSE(a.checkToken(t1));
    TEST_ASSERT_TRUE(a.checkToken(t2));
    a.end();
    TEST_ASSERT_FALSE(a.active());
    TEST_ASSERT_FALSE(a.checkToken(t2));
    TEST_ASSERT_EQUAL_STRING("", a.pin());
    TEST_ASSERT_EQUAL(static_cast<int>(AuthService::Result::kBadFormat),
                      static_cast<int>(a.authenticate("123456", 2u, t1)));
}

// ---- Request policy ----

void test_policy_csrf_and_token() {
    Rng rng;
    AuthService a;
    a.begin(nextRand, &rng, 0u);
    char tok[AuthService::kTokenBufBytes];
    a.authenticate("123456", 0u, tok);

    RequestView r;
    r.tokenHeader = tok;
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kMissingCsrf),
                      static_cast<int>(checkRequest(r, AuthLevel::kToken, true, a)));
    r.csrfHeader = "0";
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kMissingCsrf),
                      static_cast<int>(checkRequest(r, AuthLevel::kToken, true, a)));
    r.csrfHeader = "1";
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kOk),
                      static_cast<int>(checkRequest(r, AuthLevel::kToken, true, a)));
    r.tokenHeader = "deadbeefdeadbeef";
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kUnauthorized),
                      static_cast<int>(checkRequest(r, AuthLevel::kToken, true, a)));
    r.tokenHeader = nullptr;
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kUnauthorized),
                      static_cast<int>(checkRequest(r, AuthLevel::kToken, false, a)));
    // GET without CSRF requirement and no auth (e.g. none-level) passes.
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kOk),
                      static_cast<int>(checkRequest(RequestView{}, AuthLevel::kNone, false, a)));
}

void test_policy_user_path_isolation() {
    char n[64];
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kOk),
                      static_cast<int>(checkUserPath("/books//a/./b.txt", n, sizeof(n))));
    TEST_ASSERT_EQUAL_STRING("/books/a/b.txt", n);
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kOk),
                      static_cast<int>(checkUserPath("/mnt/mmcblk0p1/x", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkUserPath("/mnt/sd/x", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkUserPath("/mnt/mmcblk0p2x/y", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkUserPath("/mnt", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kBadPath),
                      static_cast<int>(checkUserPath("/books/../etc/config.cfg", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kBadPath),
                      static_cast<int>(checkUserPath("books/a", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kBadPath),
                      static_cast<int>(checkUserPath(nullptr, n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkUserPath("/etc/config.cfg", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkUserPath("/usr/fonts/fusion12.rfnt", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkUserPath("/var/state/memo.bin", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkUserPath("/booksX/a", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkUserPath("/", n, sizeof(n))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kBadPath),
                      static_cast<int>(checkUserPath("/books/aaaaaaaaaa", n, 8u)));
}

void test_policy_move_validation() {
    char f[64];
    char t[64];
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kOk),
                      static_cast<int>(checkMove("/books/a.txt", "/fonts/a.txt", f, t, sizeof(f))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kOk),
                      static_cast<int>(checkMove("/mnt/mmcblk0p1/a", "/mnt/mmcblk0p1/b/a", f, t, sizeof(f))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kCrossMount),
                      static_cast<int>(checkMove("/books/a.txt", "/mnt/mmcblk0p1/a.txt", f, t, sizeof(f))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kCrossMount),
                      static_cast<int>(checkMove("/mnt/mmcblk0p1/a.txt", "/books/a.txt", f, t, sizeof(f))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kCrossMount),
                      static_cast<int>(checkMove("/mnt/mmcblk0p1/a.txt", "/mnt/mmcblk0p2/a.txt", f, t, sizeof(f))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkMove("/books/a.txt", "/etc/config.cfg", f, t, sizeof(f))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkMove("/var/state/memo.bin", "/books/m", f, t, sizeof(f))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kForbiddenPath),
                      static_cast<int>(checkMove("/books", "/fonts/books", f, t, sizeof(f))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kBadPath),
                      static_cast<int>(checkMove("/books/d", "/books/d/sub", f, t, sizeof(f))));
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kBadPath),
                      static_cast<int>(checkMove("/books/a", "/books/../etc/a", f, t, sizeof(f))));
    // Sibling with shared prefix is not "into itself".
    TEST_ASSERT_EQUAL(static_cast<int>(PolicyError::kOk),
                      static_cast<int>(checkMove("/books/d", "/books/d2", f, t, sizeof(f))));
}

// ---- ChunkedJsonWriter ----

void test_json_nested_structure_and_commas() {
    ChunkedJsonWriter<64> w;
    w.begin(captureSink, nullptr);
    w.objectStart();
    w.key("a"); w.u32(1u);
    w.key("b"); w.arrayStart();
    w.i32(-5); w.boolean(true); w.null(); w.str("x");
    w.objectStart(); w.key("k"); w.i32(-2147483647 - 1); w.objectEnd();
    w.arrayEnd();
    w.key("c"); w.boolean(false);
    w.objectEnd();
    TEST_ASSERT_TRUE(w.finish());
    TEST_ASSERT_EQUAL_STRING("{\"a\":1,\"b\":[-5,true,null,\"x\",{\"k\":-2147483648}],\"c\":false}", gOut);
}

void test_json_escaping_and_utf8() {
    ChunkedJsonWriter<64> w;
    w.begin(captureSink, nullptr);
    w.arrayStart();
    w.str("q\"b\\n\n\r\t\x01\x7f");
    w.str("\xE4\xB8\xAD");        // valid CJK passes through
    w.str("a\xC3");               // truncated sequence
    w.str("\xC0\x80");            // overlong
    w.str("\xED\xA0\x80");        // surrogate
    w.arrayEnd();
    TEST_ASSERT_TRUE(w.finish());
    TEST_ASSERT_EQUAL_STRING(
        "[\"q\\\"b\\\\n\\n\\r\\t\\u0001\\u007f\","
        "\"\xE4\xB8\xAD\","
        "\"a\\ufffd\","
        "\"\\ufffd\\ufffd\","
        "\"\\ufffd\\ufffd\\ufffd\"]",
        gOut);
}

void test_json_chunking_preserves_content_across_small_buffer() {
    ChunkedJsonWriter<8> w;
    w.begin(captureSink, nullptr);
    w.objectStart();
    w.key("long_key_name");
    w.str("a fairly long string value that must span many chunks \"quoted\"");
    w.objectEnd();
    TEST_ASSERT_TRUE(w.finish());
    TEST_ASSERT_TRUE(gSinkCalls > 5u);
    TEST_ASSERT_EQUAL_STRING(
        "{\"long_key_name\":\"a fairly long string value that must span many chunks \\\"quoted\\\"\"}", gOut);
}

void test_json_sink_failure_latches() {
    ChunkedJsonWriter<8> w;
    gFailAfter = 2u;
    w.begin(captureSink, nullptr);
    w.arrayStart();
    for (int i = 0; i < 20; ++i) w.u32(123456u);
    w.arrayEnd();
    TEST_ASSERT_FALSE(w.ok());
    TEST_ASSERT_FALSE(w.finish());
    const size_t calls = gSinkCalls;
    w.u32(1u);
    w.flush();
    TEST_ASSERT_EQUAL_UINT32(calls, gSinkCalls);  // no further sink traffic
}

void test_json_structural_errors_are_detected() {
    ChunkedJsonWriter<32> w;
    w.begin(captureSink, nullptr);
    w.objectStart();
    w.key("a");
    w.objectEnd();  // key without value
    TEST_ASSERT_FALSE(w.ok());

    w.begin(captureSink, nullptr);
    w.arrayStart();
    TEST_ASSERT_FALSE(w.finish());  // unclosed container

    w.begin(captureSink, nullptr);
    w.key("a");  // key outside object
    TEST_ASSERT_FALSE(w.ok());

    w.begin(captureSink, nullptr);
    w.u32(1u);
    w.u32(2u);  // two top-level values
    TEST_ASSERT_FALSE(w.ok());

    w.begin(captureSink, nullptr);
    for (int i = 0; i < 40; ++i) w.arrayStart();
    TEST_ASSERT_FALSE(w.ok());  // depth limit
}

void test_json_writer_reusable_after_begin() {
    ChunkedJsonWriter<16> w;
    w.begin(nullptr, nullptr);
    TEST_ASSERT_FALSE(w.ok());
    w.begin(captureSink, nullptr);
    w.objectStart();
    w.objectEnd();
    TEST_ASSERT_TRUE(w.finish());
    TEST_ASSERT_EQUAL_STRING("{}", gOut);
}

// ---- jsonFindString ----

void test_json_find_string_accepts_flat_objects() {
    char out[16];
    TEST_ASSERT_TRUE(services::jsonFindString("{\"pin\":\"123456\"}", "pin", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("123456", out);
    TEST_ASSERT_TRUE(services::jsonFindString(" { \"a\" : 5 , \"pin\" : \"98\\\"7\" , \"b\":true } ", "pin", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("98\"7", out);
    TEST_ASSERT_TRUE(services::jsonFindString("{\"x\":\"s\",\"pin\":\"1\"}", "pin", out, sizeof(out)));
    TEST_ASSERT_EQUAL_STRING("1", out);
}

void test_json_find_string_rejects_bad_input() {
    char out[8];
    TEST_ASSERT_FALSE(services::jsonFindString(nullptr, "pin", out, sizeof(out)));
    TEST_ASSERT_FALSE(services::jsonFindString("{}", "pin", out, sizeof(out)));
    TEST_ASSERT_FALSE(services::jsonFindString("{\"a\":\"1\"}", "pin", out, sizeof(out)));
    TEST_ASSERT_FALSE(services::jsonFindString("{\"pin\":123456}", "pin", out, sizeof(out)));
    TEST_ASSERT_FALSE(services::jsonFindString("{\"pin\":\"123456\"", "pin", out, sizeof(out)));
    TEST_ASSERT_FALSE(services::jsonFindString("{\"pin\":\"123456\"} x", "pin", out, sizeof(out)));
    TEST_ASSERT_FALSE(services::jsonFindString("{\"pin\":\"12345678\"}", "pin", out, sizeof(out)));  // overflow
    TEST_ASSERT_FALSE(services::jsonFindString("{\"pin\":\"a\\nb\"}", "pin", out, sizeof(out)));   // \n unsupported
    TEST_ASSERT_FALSE(services::jsonFindString("{\"o\":{\"pin\":\"1\"}}", "pin", out, sizeof(out)));  // nested
    TEST_ASSERT_FALSE(services::jsonFindString("{\"o\":[1],\"pin\":\"1\"}", "pin", out, sizeof(out)));
    TEST_ASSERT_FALSE(services::jsonFindString("[\"pin\"]", "pin", out, sizeof(out)));
    TEST_ASSERT_FALSE(services::jsonFindString("{\"pin\":\"1\"}", "pin", out, 0u));
    TEST_ASSERT_FALSE(services::jsonFindString("{\"pinx\":\"1\"}", "pin", out, sizeof(out)));
}

// ---- api_codecs (Config / MemoSlip / Weather) ----

void test_config_json_omits_write_only_and_internal() {
    Config cfg{};
    configInitDefaults(cfg);
    std::snprintf(cfg.wifiSsid, sizeof(cfg.wifiSsid), "HomeNet");
    std::snprintf(cfg.wifiPassword, sizeof(cfg.wifiPassword), "Secret123");
    std::snprintf(cfg.lastBookPath, sizeof(cfg.lastBookPath), "/books/a.txt");
    cfg.lastBookOffset = 999u;
    cfg.utcOffsetMinutes = 480;

    ChunkedJsonWriter<64> w;
    w.begin(captureSink, nullptr);
    TEST_ASSERT_TRUE(writePublicConfigJson(cfg, w));
    TEST_ASSERT_TRUE(w.finish());
    TEST_ASSERT_NOT_NULL(std::strstr(gOut, "\"wifiSsid\":\"HomeNet\""));
    TEST_ASSERT_NOT_NULL(std::strstr(gOut, "\"utcOffsetMinutes\":480"));
    TEST_ASSERT_NOT_NULL(std::strstr(gOut, "\"wifiAutoConnectEnabled\":true"));
    TEST_ASSERT_NOT_NULL(std::strstr(gOut, "\"readingFontSizePx\":12"));
    TEST_ASSERT_NOT_NULL(std::strstr(gOut, "\"kinsokuEnabled\":true"));
    TEST_ASSERT_NULL(std::strstr(gOut, "wifiPassword"));
    TEST_ASSERT_NULL(std::strstr(gOut, "Secret123"));
    TEST_ASSERT_NULL(std::strstr(gOut, "lastBookPath"));
    TEST_ASSERT_NULL(std::strstr(gOut, "lastBookOffset"));
    TEST_ASSERT_NULL(std::strstr(gOut, "lastApp"));
}

void test_config_patch_validates_types_access_and_ranges() {
    Config cfg{};
    configInitDefaults(cfg);
    Config scratch = cfg;
    TEST_ASSERT_TRUE(applyConfigPatchJson(
        "{\"readingFontSizePx\":20,\"readingLayout\":\"compact\",\"invertDisplayEnabled\":true,"
        "\"utcOffsetMinutes\":-300,\"wifiSsid\":\"MyAP\",\"wifiPassword\":\"p@ss\","
        "\"wifiAutoConnectEnabled\":false}",
        scratch));
    TEST_ASSERT_EQUAL_UINT8(20u, scratch.readingFontSizePx);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(LayoutPreset::kCompact), scratch.readingLayout);
    TEST_ASSERT_TRUE(scratch.invertDisplayEnabled);
    TEST_ASSERT_EQUAL_INT16(-300, scratch.utcOffsetMinutes);
    TEST_ASSERT_EQUAL_STRING("MyAP", scratch.wifiSsid);
    TEST_ASSERT_EQUAL_STRING("p@ss", scratch.wifiPassword);
    TEST_ASSERT_FALSE(scratch.wifiAutoConnectEnabled);

    TEST_ASSERT_TRUE(applyConfigPatchJson(
        R"({"autoTurnIntervalSeconds":25,"timeRegion":"berlin","startupScreen":"last","autoTimeSyncEnabled":true})",
        scratch));
    TEST_ASSERT_EQUAL_UINT8(25u, scratch.autoTurnIntervalSeconds);
    TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(TimeRegion::kBerlin), scratch.timeRegion);
    TEST_ASSERT_TRUE(scratch.autoTimeSyncEnabled);
    // Legacy enum alias remains parseable, but canonical field names only are accepted by API.
    TEST_ASSERT_TRUE(applyConfigPatchJson(R"({"timeRegion":"Europe/Berlin"})", scratch));
    TEST_ASSERT_FALSE(applyConfigPatchJson(R"({"fontPixelSize":16})", scratch));
    TEST_ASSERT_FALSE(applyConfigPatchJson(R"({"lastApp":3})", scratch));
    TEST_ASSERT_FALSE(applyConfigPatchJson(R"({"autoTurnIntervalSeconds":11})", scratch));
    TEST_ASSERT_FALSE(applyConfigPatchJson(R"({"clockFullCleanMinutes":0})", scratch));

    // Empty patch is valid
    TEST_ASSERT_TRUE(applyConfigPatchJson("{}", scratch));

    // Reject internal fields, unknown keys, wrong types, out-of-range values
    TEST_ASSERT_FALSE(applyConfigPatchJson("{\"lastBookPath\":\"/books/x.txt\"}", scratch));
    TEST_ASSERT_FALSE(applyConfigPatchJson("{\"lastBookOffset\":12}", scratch));
    TEST_ASSERT_FALSE(applyConfigPatchJson("{\"unknownKey\":1}", scratch));
    TEST_ASSERT_FALSE(applyConfigPatchJson("{\"readingFontSizePx\":13}", scratch));       // not in allowedValues
    TEST_ASSERT_FALSE(applyConfigPatchJson("{\"readingFontSizePx\":\"16\"}", scratch));   // wrong JSON type
    TEST_ASSERT_FALSE(applyConfigPatchJson("{\"invertDisplayEnabled\":1}", scratch));        // bool expected
    TEST_ASSERT_FALSE(applyConfigPatchJson("{\"utcOffsetMinutes\":900}", scratch));   // > 840
    TEST_ASSERT_FALSE(applyConfigPatchJson("{\"wifiSsid\":\"line1\\nline2\"}", scratch));  // newline in config text
}

void test_memo_slip_json_roundtrip_and_limits() {
    MemoSlip slip{};
    TEST_ASSERT_TRUE(parseMemoSlipJson(
        "{\"title\":\"Note\",\"body\":\"Line 1\\nLine 2\",\"qrPayload\":\"https://example.com\"}",
        slip));
    TEST_ASSERT_EQUAL_STRING("Note", slip.title);
    TEST_ASSERT_EQUAL_STRING("Line 1\nLine 2", slip.body);
    TEST_ASSERT_EQUAL_STRING("https://example.com", slip.qrPayload);

    ChunkedJsonWriter<64> w;
    w.begin(captureSink, nullptr);
    TEST_ASSERT_TRUE(writeMemoSlipJson(slip, w));
    TEST_ASSERT_TRUE(w.finish());
    TEST_ASSERT_EQUAL_STRING(
        "{\"title\":\"Note\",\"body\":\"Line 1\\nLine 2\",\"qrPayload\":\"https://example.com\"}",
        gOut);

    // Reject unknown keys and non-string values
    TEST_ASSERT_FALSE(parseMemoSlipJson("{\"title\":123}", slip));
    TEST_ASSERT_FALSE(parseMemoSlipJson("{\"extra\":\"x\"}", slip));
    // Reject title overflow (>= 40 bytes)
    TEST_ASSERT_FALSE(parseMemoSlipJson(
        "{\"title\":\"0123456789012345678901234567890123456789\"}", slip));
}

// ---- Captive portal policy ----

void test_captive_portal_host_matching() {
    TEST_ASSERT_TRUE(isPortalHostLocal(nullptr, "192.168.4.1"));
    TEST_ASSERT_TRUE(isPortalHostLocal("", "192.168.4.1"));
    TEST_ASSERT_TRUE(isPortalHostLocal("192.168.4.1", "192.168.4.1"));
    TEST_ASSERT_TRUE(isPortalHostLocal("192.168.4.1:80", "192.168.4.1"));
    TEST_ASSERT_FALSE(isPortalHostLocal("192.168.4.10", "192.168.4.1"));
    TEST_ASSERT_FALSE(isPortalHostLocal("captive.apple.com", "192.168.4.1"));
    TEST_ASSERT_FALSE(isPortalHostLocal("192.168.4.1.evil", "192.168.4.1"));
    TEST_ASSERT_FALSE(isPortalHostLocal("192.168.4.1@evil", "192.168.4.1"));
    TEST_ASSERT_FALSE(isPortalHostLocal("192.168.4.1", ""));
}

void test_captive_portal_api_paths_are_exempt() {
    TEST_ASSERT_TRUE(isApiContractPath("/api"));
    TEST_ASSERT_TRUE(isApiContractPath("/api/"));
    TEST_ASSERT_TRUE(isApiContractPath("/api/auth"));
    TEST_ASSERT_FALSE(isApiContractPath("/apix"));
    TEST_ASSERT_FALSE(isApiContractPath("/"));
    TEST_ASSERT_FALSE(isApiContractPath("/generate_204"));
    TEST_ASSERT_FALSE(isApiContractPath(nullptr));
}

void test_captive_portal_redirect_policy() {
    // AP navigation requests through hijacked hosts redirect to the local console.
    TEST_ASSERT_TRUE(shouldRedirectPortalRequest(true, true, "/", "captive.apple.com", "192.168.4.1"));
    TEST_ASSERT_FALSE(shouldRedirectPortalRequest(true, true, "/", "192.168.4.1", "192.168.4.1"));
    TEST_ASSERT_FALSE(shouldRedirectPortalRequest(true, true, "/", "192.168.4.1:80", "192.168.4.1"));
    // STA mode must never hijack LAN host headers.
    TEST_ASSERT_FALSE(shouldRedirectPortalRequest(false, true, "/", "captive.apple.com", "192.168.4.1"));
    // Non-navigation methods and API routes keep their normal responses.
    TEST_ASSERT_FALSE(shouldRedirectPortalRequest(true, false, "/", "captive.apple.com", "192.168.4.1"));
    TEST_ASSERT_FALSE(shouldRedirectPortalRequest(true, true, "/api/system", "captive.apple.com", "192.168.4.1"));

    // Unknown OS probe paths and browser assets redirect; API 404s stay JSON.
    TEST_ASSERT_TRUE(shouldRedirectMissingPortalPath(true, true, "/generate_204"));
    TEST_ASSERT_TRUE(shouldRedirectMissingPortalPath(true, true, "/hotspot-detect.html"));
    TEST_ASSERT_TRUE(shouldRedirectMissingPortalPath(true, true, "/connecttest.txt"));
    TEST_ASSERT_TRUE(shouldRedirectMissingPortalPath(true, true, "/favicon.ico"));
    TEST_ASSERT_FALSE(shouldRedirectMissingPortalPath(true, true, "/api/unknown"));
    TEST_ASSERT_FALSE(shouldRedirectMissingPortalPath(true, false, "/generate_204"));
    TEST_ASSERT_FALSE(shouldRedirectMissingPortalPath(false, true, "/generate_204"));
}

void test_weather_json_parse_valid_and_invalid() {
    WeatherSnapshot snap{};
    TEST_ASSERT_TRUE(parseWeatherJson(
        "{\"city\":\"Shanghai\",\"condition\":\"Clear\",\"condCode\":1,\"tempTenths\":235,"
        "\"minTenths\":180,\"maxTenths\":265,\"humidityPct\":60,\"windScale\":4,\"updatedUtcSec\":1700000000,"
        "\"days\":[{\"label\":\"Mon\",\"cond\":\"Clear\",\"lowC\":18,\"highC\":26,\"condCode\":1,\"labelSlot\":1,\"popPct\":20},"
        "{\"label\":\"Tue\",\"cond\":\"Rain\",\"lowC\":-2,\"highC\":5,\"condCode\":6,\"labelSlot\":2}]}",
        100u, snap));
    TEST_ASSERT_EQUAL_STRING("Shanghai", snap.city);
    TEST_ASSERT_EQUAL_INT16(235, snap.tempTenths);
    TEST_ASSERT_EQUAL_INT16(180, snap.minTenths);
    TEST_ASSERT_EQUAL_INT16(265, snap.maxTenths);
    TEST_ASSERT_EQUAL_UINT8(60u, snap.humidityPct);
    TEST_ASSERT_EQUAL_UINT32(1700000000u, snap.updatedUtcSec);
    TEST_ASSERT_EQUAL_UINT8(2u, snap.forecastCount);
    TEST_ASSERT_EQUAL_INT8(-2, snap.days[1].lowC);
    TEST_ASSERT_EQUAL_INT8(5, snap.days[1].highC);
    TEST_ASSERT_TRUE(WeatherStore::validate(snap));
    TEST_ASSERT_EQUAL_UINT8(4u, snap.windScale);
    TEST_ASSERT_EQUAL_UINT8(20u, snap.dayPopPct[0]);
    TEST_ASSERT_EQUAL_UINT8(0xFFu, snap.dayPopPct[1]);

    TEST_ASSERT_FALSE(parseWeatherJson("{\"condCode\":1,\"tempTenths\":200,\"windScale\":18}", 100u, snap));
    TEST_ASSERT_FALSE(parseWeatherJson(
        "{\"condCode\":1,\"tempTenths\":200,\"days\":[{\"lowC\":1,\"highC\":2,\"popPct\":101}]}",
        100u, snap));
    // Version v2 snapshots are rejected so stale persistent binaries drop cleanly (ADR-0030).
    WeatherSnapshot legacy = WeatherSnapshot::empty();
    legacy.condCode = 1;
    legacy.tempTenths = 200;
    legacy.version = 2;
    legacy.checksum = WeatherStore::computeChecksum(legacy);
    TEST_ASSERT_FALSE(WeatherStore::validate(legacy));

    // Missing condition and condCode -> hasData() is false -> rejected
    TEST_ASSERT_FALSE(parseWeatherJson("{\"tempTenths\":200}", 100u, snap));
    // Missing tempTenths -> rejected
    TEST_ASSERT_FALSE(parseWeatherJson("{\"condCode\":1}", 100u, snap));
    // Out-of-range temp / humidity / condCode / >3 days
    TEST_ASSERT_FALSE(parseWeatherJson("{\"condCode\":1,\"tempTenths\":800}", 100u, snap));
    TEST_ASSERT_FALSE(parseWeatherJson("{\"condCode\":1,\"tempTenths\":200,\"humidityPct\":101}", 100u, snap));
    TEST_ASSERT_FALSE(parseWeatherJson("{\"condCode\":99,\"tempTenths\":200}", 100u, snap));
    TEST_ASSERT_FALSE(parseWeatherJson(
        "{\"condCode\":1,\"tempTenths\":200,\"days\":[{\"lowC\":1,\"highC\":2},"
        "{\"lowC\":1,\"highC\":2},{\"lowC\":1,\"highC\":2},{\"lowC\":1,\"highC\":2}]}",
        100u, snap));
}

void test_system_time_unix_epoch_and_calendar_limits() {
    uint32_t seconds = 123;
    TEST_ASSERT_FALSE(runtimeUtcSeconds(-1, seconds));
    TEST_ASSERT_FALSE(runtimeUtcSeconds(1577836800LL + (1LL << 32), seconds));
    TEST_ASSERT_EQUAL_UINT32(123, seconds);
    TEST_ASSERT_TRUE(parseSystemTimeJson(R"({"utcSeconds":1577836800})", seconds));
    TEST_ASSERT_EQUAL_UINT32(0, seconds);
    TEST_ASSERT_TRUE(parseSystemTimeJson(R"({"utcSeconds":1709164800})", seconds));
    const auto leapDay = telemetry::DateTime::fromSeconds(seconds);
    TEST_ASSERT_EQUAL_UINT16(2024, leapDay.year);
    TEST_ASSERT_EQUAL_UINT8(2, leapDay.month);
    TEST_ASSERT_EQUAL_UINT8(29, leapDay.day);
    TEST_ASSERT_EQUAL_UINT32(1709164800u, systemUnixSeconds(leapDay.seconds()));
    TEST_ASSERT_TRUE(parseSystemTimeJson(R"({"utcSeconds":4102444799})", seconds));
    TEST_ASSERT_FALSE(parseSystemTimeJson(R"({"utcSeconds":4102444800})", seconds));
    TEST_ASSERT_FALSE(parseSystemTimeJson(R"({"utcSeconds":1577836799})", seconds));
    TEST_ASSERT_FALSE(parseSystemTimeJson(R"({"utcSeconds":-1600000000})", seconds));
    TEST_ASSERT_FALSE(parseSystemTimeJson(R"({"utcSeconds":4294967296})", seconds));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_system_time_unix_epoch_and_calendar_limits);
    RUN_TEST(test_config_json_omits_write_only_and_internal);
    RUN_TEST(test_config_patch_validates_types_access_and_ranges);
    RUN_TEST(test_memo_slip_json_roundtrip_and_limits);
    RUN_TEST(test_weather_json_parse_valid_and_invalid);
    RUN_TEST(test_json_find_string_accepts_flat_objects);
    RUN_TEST(test_json_find_string_rejects_bad_input);
    RUN_TEST(test_auth_pin_format_and_success_issues_token);
    RUN_TEST(test_auth_small_pin_is_zero_padded);
    RUN_TEST(test_auth_bad_format_does_not_consume_attempt);
    RUN_TEST(test_auth_backoff_doubles_and_locked_attempts_are_free);
    RUN_TEST(test_auth_backoff_caps_and_pin_regenerates_after_threshold);
    RUN_TEST(test_auth_lockout_is_wrap_safe);
    RUN_TEST(test_auth_reauth_rotates_token_and_end_wipes);
    RUN_TEST(test_policy_csrf_and_token);
    RUN_TEST(test_policy_user_path_isolation);
    RUN_TEST(test_policy_move_validation);
    RUN_TEST(test_captive_portal_host_matching);
    RUN_TEST(test_captive_portal_api_paths_are_exempt);
    RUN_TEST(test_captive_portal_redirect_policy);
    RUN_TEST(test_json_nested_structure_and_commas);
    RUN_TEST(test_json_escaping_and_utf8);
    RUN_TEST(test_json_chunking_preserves_content_across_small_buffer);
    RUN_TEST(test_json_sink_failure_latches);
    RUN_TEST(test_json_structural_errors_are_detected);
    RUN_TEST(test_json_writer_reusable_after_begin);
    return UNITY_END();
}
