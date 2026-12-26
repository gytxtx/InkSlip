#include "qr_code.h"
#include "progmem.h"

#include <cstring>

namespace gfx {

namespace {

struct VersionSpec {
    uint8_t totalCodewords;
    uint8_t dataCodewords;
    uint8_t ecCodewords;
    uint8_t byteCapacity;
};

// ISO/IEC 18004 Table 9, Versions 1..5, ECC Level L (single RS block each).
constexpr VersionSpec kSpecs[QrCode::kMaxVersion] = {
    {26, 19, 7, 17},     // V1: 21x21
    {44, 34, 10, 32},    // V2: 25x25
    {70, 55, 15, 53},    // V3: 29x29
    {100, 80, 20, 78},   // V4: 33x33
    {134, 108, 26, 106}, // V5: 37x37
};

uint8_t gfMul(uint8_t a, uint8_t b) {
    uint8_t r = 0;
    for (uint8_t i = 0; i < 8; ++i) {
        if (b & 1u) r ^= a;
        const bool hi = (a & 0x80u) != 0;
        a = static_cast<uint8_t>(a << 1);
        if (hi) a ^= 0x1Du;  // Primitive polynomial x^8 + x^4 + x^3 + x^2 + 1 (0x11D)
        b >>= 1;
    }
    return r;
}

void computeReedSolomon(const uint8_t* data, uint8_t dataLen,
                        uint8_t* ecOut, uint8_t ecLen) {
    // Build monic generator polynomial of degree ecLen:
    // gen[0..ecLen-1] holds coefficients for x^(ecLen-1) down to x^0.
    uint8_t gen[30]{};
    gen[ecLen - 1] = 1;
    uint8_t root = 1;
    for (uint8_t i = 0; i < ecLen; ++i) {
        for (uint8_t j = 0; j < ecLen; ++j) {
            gen[j] = gfMul(gen[j], root);
            if (j + 1 < ecLen) {
                gen[j] ^= gen[j + 1];
            }
        }
        root = gfMul(root, 2);
    }

    std::memset(ecOut, 0, ecLen);
    for (uint8_t i = 0; i < dataLen; ++i) {
        const uint8_t factor = static_cast<uint8_t>(data[i] ^ ecOut[0]);
        std::memmove(ecOut, ecOut + 1, ecLen - 1);
        ecOut[ecLen - 1] = 0;
        for (uint8_t j = 0; j < ecLen; ++j) {
            ecOut[j] ^= gfMul(gen[j], factor);
        }
    }
}

bool maskBit(uint8_t mask, uint8_t x, uint8_t y) {
    switch (mask) {
        case 0: return ((x + y) & 1u) == 0;
        case 1: return (y & 1u) == 0;
        case 2: return (x % 3u) == 0;
        case 3: return ((x + y) % 3u) == 0;
        case 4: return (((y / 2u) + (x / 3u)) & 1u) == 0;
        case 5: return (((x * y) & 1u) + ((x * y) % 3u)) == 0;
        case 6: return ((((x * y) & 1u) + ((x * y) % 3u)) & 1u) == 0;
        case 7: return ((((x + y) & 1u) + ((x * y) % 3u)) & 1u) == 0;
        default: return false;
    }
}

uint16_t formatInfoBits(uint8_t mask) {
    // ECC Level L = 01
    const uint16_t data = static_cast<uint16_t>((0x01u << 3) | (mask & 0x07u));
    uint16_t rem = data;
    for (int i = 0; i < 10; ++i) {
        rem = static_cast<uint16_t>((rem << 1) ^ ((rem >> 9) * 0x537u));
    }
    return static_cast<uint16_t>(((data << 10) | rem) ^ 0x5412u);
}

bool appendEscapedWifiField(const char* src, char* out, size_t outCap, size_t& pos) {
    if (!src) return true;
    for (const char* p = src; *p != '\0'; ++p) {
        const char c = *p;
        if (c == '\\' || c == ';' || c == ',' || c == '"' || c == ':') {
            if (pos + 2 >= outCap) return false;
            out[pos++] = '\\';
            out[pos++] = c;
        } else {
            if (pos + 1 >= outCap) return false;
            out[pos++] = c;
        }
    }
    return true;
}

bool appendLiteralPgm(const char* pgmLit, char* out, size_t outCap, size_t& pos) {
    for (;;) {
        const char c = static_cast<char>(INKSLIP_PGM_READ_U8(pgmLit++));
        if (c == '\0') break;
        if (pos + 1u >= outCap) return false;
        out[pos++] = c;
    }
    return true;
}

}  // namespace

bool QrCode::formatWifiPayload(const char* ssid, const char* pass,
                               char* out, size_t outCap) {
    if (!ssid || ssid[0] == '\0' || !out || outCap < 16) return false;
    size_t pos = 0;
    const bool hasPass = pass && pass[0] != '\0';
    if (!appendLiteralPgm(hasPass ? INKSLIP_PSTR("WIFI:T:WPA;S:") : INKSLIP_PSTR("WIFI:T:nopass;S:"),
                          out, outCap, pos)) {
        return false;
    }
    if (!appendEscapedWifiField(ssid, out, outCap, pos)) return false;
    if (hasPass) {
        if (!appendLiteralPgm(INKSLIP_PSTR(";P:"), out, outCap, pos)) return false;
        if (!appendEscapedWifiField(pass, out, outCap, pos)) return false;
    }
    if (!appendLiteralPgm(INKSLIP_PSTR(";;"), out, outCap, pos)) return false;
    out[pos] = '\0';
    return true;
}

void QrCode::clearGrid() {
    std::memset(modules_, 0, sizeof(modules_));
    std::memset(functionMask_, 0, sizeof(functionMask_));
}

bool QrCode::module(uint8_t x, uint8_t y) const {
    if (x >= size_ || y >= size_) return false;
    const size_t bit = static_cast<size_t>(y) * size_ + x;
    return (modules_[bit >> 3] & (1u << (bit & 7u))) != 0;
}

void QrCode::setModule(uint8_t x, uint8_t y, bool dark) {
    if (x >= size_ || y >= size_) return;
    const size_t bit = static_cast<size_t>(y) * size_ + x;
    const uint8_t mask = static_cast<uint8_t>(1u << (bit & 7u));
    if (dark) {
        modules_[bit >> 3] |= mask;
    } else {
        modules_[bit >> 3] &= static_cast<uint8_t>(~mask);
    }
}

bool QrCode::isFunction(uint8_t x, uint8_t y) const {
    if (x >= size_ || y >= size_) return true;
    const size_t bit = static_cast<size_t>(y) * size_ + x;
    return (functionMask_[bit >> 3] & (1u << (bit & 7u))) != 0;
}

void QrCode::setFunction(uint8_t x, uint8_t y, bool dark) {
    if (x >= size_ || y >= size_) return;
    const size_t bit = static_cast<size_t>(y) * size_ + x;
    const uint8_t mask = static_cast<uint8_t>(1u << (bit & 7u));
    functionMask_[bit >> 3] |= mask;
    if (dark) {
        modules_[bit >> 3] |= mask;
    } else {
        modules_[bit >> 3] &= static_cast<uint8_t>(~mask);
    }
}

void QrCode::drawFinder(uint8_t cx, uint8_t cy) {
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            const int x = static_cast<int>(cx) + dx;
            const int y = static_cast<int>(cy) + dy;
            if (x < 0 || y < 0 || x >= size_ || y >= size_) continue;
            const int ax = dx < 0 ? -dx : dx;
            const int ay = dy < 0 ? -dy : dy;
            const int dist = ax > ay ? ax : ay;
            const bool dark = (dist != 2 && dist != 4);
            setFunction(static_cast<uint8_t>(x), static_cast<uint8_t>(y), dark);
        }
    }
}

void QrCode::drawAlignment(uint8_t cx, uint8_t cy) {
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            const int ax = dx < 0 ? -dx : dx;
            const int ay = dy < 0 ? -dy : dy;
            const int dist = ax > ay ? ax : ay;
            setFunction(static_cast<uint8_t>(cx + dx),
                        static_cast<uint8_t>(cy + dy), dist != 1);
        }
    }
}

void QrCode::drawFormatBits(uint8_t mask) {
    const uint16_t bits = formatInfoBits(mask);
    // Copy 1: around top-left finder
    for (uint8_t i = 0; i <= 5; ++i) {
        setFunction(i, 8, ((bits >> (14 - i)) & 1u) != 0);
    }
    setFunction(7, 8, ((bits >> 8) & 1u) != 0);
    setFunction(8, 8, ((bits >> 7) & 1u) != 0);
    setFunction(8, 7, ((bits >> 6) & 1u) != 0);
    for (uint8_t i = 0; i <= 5; ++i) {
        setFunction(8, static_cast<uint8_t>(5 - i), ((bits >> (5 - i)) & 1u) != 0);
    }

    // Copy 2: bottom-left vertical & top-right horizontal
    for (uint8_t i = 0; i <= 6; ++i) {
        setFunction(8, static_cast<uint8_t>(size_ - 1 - i),
                    ((bits >> (14 - i)) & 1u) != 0);
    }
    for (uint8_t i = 0; i <= 7; ++i) {
        setFunction(static_cast<uint8_t>(size_ - 8 + i), 8,
                    ((bits >> (7 - i)) & 1u) != 0);
    }
    // Always-dark module at (8, size - 8)
    setFunction(8, static_cast<uint8_t>(size_ - 8), true);
}

void QrCode::applyMask(uint8_t mask) {
    for (uint8_t y = 0; y < size_; ++y) {
        for (uint8_t x = 0; x < size_; ++x) {
            if (!isFunction(x, y) && maskBit(mask, x, y)) {
                setModule(x, y, !module(x, y));
            }
        }
    }
}

uint32_t QrCode::penaltyScore() const {
    uint32_t score = 0;

    // Rule 1: runs of >= 5 same-colored modules in rows and columns
    // Rule 3: finder-like 1:1:3:1:1 patterns (with 4 light modules on either side)
    auto scoreLine = [&](bool horizontal) {
        for (uint8_t i = 0; i < size_; ++i) {
            bool prev = horizontal ? module(0, i) : module(i, 0);
            uint8_t run = 1;
            uint16_t window = prev ? 1u : 0u;
            for (uint8_t j = 1; j < size_; ++j) {
                const bool cur = horizontal ? module(j, i) : module(i, j);
                if (cur == prev) {
                    ++run;
                } else {
                    if (run >= 5) score += 3u + static_cast<uint32_t>(run - 5u);
                    prev = cur;
                    run = 1;
                }
                window = static_cast<uint16_t>(((window << 1) | (cur ? 1u : 0u)) & 0x7FFu);
                if (j >= 10 && (window == 0x5D0u || window == 0x05Du)) {
                    score += 40u;
                }
            }
            if (run >= 5) score += 3u + static_cast<uint32_t>(run - 5u);
        }
    };
    scoreLine(true);
    scoreLine(false);

    // Rule 2: 2x2 blocks of same color
    for (uint8_t y = 0; y + 1 < size_; ++y) {
        for (uint8_t x = 0; x + 1 < size_; ++x) {
            const bool c = module(x, y);
            if (c == module(static_cast<uint8_t>(x + 1), y) &&
                c == module(x, static_cast<uint8_t>(y + 1)) &&
                c == module(static_cast<uint8_t>(x + 1), static_cast<uint8_t>(y + 1))) {
                score += 3u;
            }
        }
    }

    // Rule 4: balance of dark modules
    uint32_t dark = 0;
    for (uint8_t y = 0; y < size_; ++y) {
        for (uint8_t x = 0; x < size_; ++x) {
            if (module(x, y)) ++dark;
        }
    }
    const uint32_t total = static_cast<uint32_t>(size_) * size_;
    const int32_t diff = static_cast<int32_t>(dark * 20u) - static_cast<int32_t>(total * 10u);
    const uint32_t absDiff = static_cast<uint32_t>(diff < 0 ? -diff : diff);
    score += (absDiff / total) * 10u;

    return score;
}

bool QrCode::encode(const char* text) {
    if (!text) return false;
    return encode(reinterpret_cast<const uint8_t*>(text), std::strlen(text));
}

bool QrCode::encode(const uint8_t* data, size_t len) {
    version_ = 0;
    size_ = 0;
    clearGrid();
    if (!data || len == 0 || len > kMaxBytes) return false;

    uint8_t ver = 0;
    for (uint8_t v = 1; v <= kMaxVersion; ++v) {
        if (len <= kSpecs[v - 1].byteCapacity) {
            ver = v;
            break;
        }
    }
    if (ver == 0) return false;

    const VersionSpec& spec = kSpecs[ver - 1];
    version_ = ver;
    size_ = static_cast<uint8_t>(4u * ver + 17u);

    // 1. Build bit stream -> data codewords + Reed-Solomon ECC codewords.
    uint8_t codewords[134]{};
    size_t bitPos = 0;
    auto pushBits = [&](uint32_t val, uint8_t count) {
        for (int i = count - 1; i >= 0; --i) {
            if ((val >> i) & 1u) {
                codewords[bitPos >> 3] |= static_cast<uint8_t>(0x80u >> (bitPos & 7u));
            }
            ++bitPos;
        }
    };

    pushBits(0x04u, 4);                        // Byte mode indicator
    pushBits(static_cast<uint32_t>(len), 8);   // Character count (8-bit for V1..V9)
    for (size_t i = 0; i < len; ++i) {
        pushBits(data[i], 8);
    }

    const size_t dataBits = static_cast<size_t>(spec.dataCodewords) * 8u;
    const size_t termBits = (dataBits - bitPos < 4u) ? (dataBits - bitPos) : 4u;
    pushBits(0, static_cast<uint8_t>(termBits));
    if (bitPos & 7u) {
        pushBits(0, static_cast<uint8_t>(8u - (bitPos & 7u)));
    }
    size_t cwPos = bitPos >> 3;
    bool alt = false;
    while (cwPos < spec.dataCodewords) {
        codewords[cwPos++] = alt ? 0x11u : 0xECu;
        alt = !alt;
    }

    computeReedSolomon(codewords, spec.dataCodewords,
                       codewords + spec.dataCodewords, spec.ecCodewords);

    // 2. Place function patterns: timing, finders, alignment, placeholder format info.
    for (uint8_t i = 0; i < size_; ++i) {
        setFunction(6, i, (i & 1u) == 0);
        setFunction(i, 6, (i & 1u) == 0);
    }
    drawFinder(3, 3);
    drawFinder(static_cast<uint8_t>(size_ - 4), 3);
    drawFinder(3, static_cast<uint8_t>(size_ - 4));
    if (ver >= 2) {
        const uint8_t pos = static_cast<uint8_t>(size_ - 7);
        drawAlignment(pos, pos);
    }
    drawFormatBits(0);  // Reserve format info + dark module before data placement

    // 3. Place codeword bits in standard upward/downward 2-column zigzag.
    const size_t totalBits = static_cast<size_t>(spec.totalCodewords) * 8u;
    size_t bitIdx = 0;
    bool upward = true;
    for (int right = static_cast<int>(size_) - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;  // Skip vertical timing column
        for (uint8_t step = 0; step < size_; ++step) {
            const uint8_t y = upward ? static_cast<uint8_t>(size_ - 1 - step) : step;
            for (uint8_t col = 0; col < 2; ++col) {
                const uint8_t x = static_cast<uint8_t>(right - col);
                if (!isFunction(x, y)) {
                    bool dark = false;
                    if (bitIdx < totalBits) {
                        dark = ((codewords[bitIdx >> 3] >> (7u - (bitIdx & 7u))) & 1u) != 0;
                    }
                    setModule(x, y, dark);
                    ++bitIdx;
                }
            }
        }
        upward = !upward;
    }

    // 4. Try all 8 mask patterns and select the one with the lowest ISO penalty score.
    uint8_t bestMask = 0;
    uint32_t bestPenalty = 0xFFFFFFFFu;
    for (uint8_t m = 0; m < 8; ++m) {
        applyMask(m);
        drawFormatBits(m);
        const uint32_t pen = penaltyScore();
        if (pen < bestPenalty) {
            bestPenalty = pen;
            bestMask = m;
        }
        applyMask(m);  // XOR is self-inverse -> restore unmasked data modules
    }

    applyMask(bestMask);
    drawFormatBits(bestMask);
    return true;
}

}  // namespace gfx
