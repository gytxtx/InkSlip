#include "utility_screens.h"
#include "utility_screens_internal.h"

#include <cstdio>
#include <cstring>

#include "display_numerals.h"
#include "progmem.h"
#include "qr_code.h"
#include "system_bar.h"

namespace apps {

namespace {
using detail::activeLang;
}  // namespace

// --- TransferScreen ---
const char* TransferScreen::barTitle() const {
    return services::i18n::tr(activeLang(config_), services::i18n::StrId::kTransferTitle);
}

runtime::TransferWorkspace* TransferScreen::workspace() const {
    return arenaRef_ ? arenaRef_->resolve(wsHandle_) : nullptr;
}

void TransferScreen::onEnter(runtime::ScreenContext& ctx) {
    config_ = &ctx.config;
    arenaRef_ = &ctx.arena;
    runtime::TransferWorkspace* ws = ctx.arena.acquireTransfer(core::AppId::kTransfer, &wsHandle_);
    if (ws && ws->pairingPin[0] == '\0') {
        INKSLIP_PGM_STRNCPY(ws->apSsid, INKSLIP_PSTR("InkSlip-AP"), sizeof(ws->apSsid) - 1u);
        INKSLIP_PGM_STRNCPY(ws->url, INKSLIP_PSTR("http://192.168.4.1"), sizeof(ws->url) - 1u);
        INKSLIP_PGM_STRNCPY(ws->pairingPin, INKSLIP_PSTR("000000"), sizeof(ws->pairingPin) - 1u);
        ws->isApMode = true;
    }
    showWifiQr_ = false;
}

void TransferScreen::onSuspend(runtime::ScreenContext& ctx) {
    (void)ctx.arena.release(wsHandle_);
    arenaRef_ = nullptr;
}

void TransferScreen::onResume(runtime::ScreenContext& ctx) {
    onEnter(ctx);
}

void TransferScreen::onExit(runtime::ScreenContext& ctx) {
    (void)ctx.arena.release(wsHandle_);
    arenaRef_ = nullptr;
}

void TransferScreen::onEvent(const core::Event& ev, runtime::ScreenContext& ctx) {
    config_ = &ctx.config;
    if (ev.type != core::EventType::kAction) return;
    runtime::TransferWorkspace* ws = workspace();
    if (ev.data.action == core::Action::kNext || ev.data.action == core::Action::kPrev) {
        if (ws && ws->isApMode) {
            showWifiQr_ = !showWifiQr_;
            ctx.compositor.invalidate(ctx.compositor.contentRect());
        }
    } else if (ev.data.action == core::Action::kBack) {
        ctx.commands.push(core::Command::simple(core::CommandType::kExitTransfer));
    }
}

void TransferScreen::render(gfx::Canvas& canvas, const gfx::FontRenderer& font,
                            core::Rect viewport, core::Rect damage) {
    const auto lang = activeLang(config_);
    using services::i18n::StrId;
    using services::i18n::tr;

    const int16_t top = compositor::SystemBar::heightFor(viewport);
    const core::Rect content{0, top, viewport.w, static_cast<int16_t>(viewport.h - top)};
    const bool large = (viewport.h >= 200);
    const int16_t marginX = compositor::SystemBar::marginXFor(viewport);

    const int16_t maxQrW = static_cast<int16_t>((viewport.w * 40) / 100);
    const int16_t qrSide = content.h < maxQrW ? content.h : maxQrW;
    const int16_t divX = static_cast<int16_t>(viewport.w - marginX - qrSide - marginX);
    const core::Rect qrArea{static_cast<int16_t>(divX + marginX), content.y, qrSide, content.h};

    if (const runtime::TransferWorkspace* ws = workspace()) {
        if (ws->staConnecting) {
            uikit::drawEmptyState(canvas, font, content, nullptr,
                                  tr(lang, StrId::kTransferConnecting),
                                  ws->staSsid[0] ? ws->staSsid : nullptr);
            return;
        }
        // Vertical 1px divider separating left info from right QR zone (ADR-0022).
        canvas.drawVLine(divX, static_cast<int16_t>(content.y + 6),
                         static_cast<int16_t>(content.h - 12), true);

        if (qrArea.intersects(damage)) {
            char payload[96];
            if (showWifiQr_ && ws->isApMode) {
                gfx::QrCode::formatWifiPayload(ws->apSsid, ws->apPass, payload, sizeof(payload));
            } else {
                std::snprintf(payload, sizeof(payload), "%s", ws->url);
            }
            const bool invertQr = config_ && config_->invertDisplayEnabled;
            const char* qrCaption = large ? (showWifiQr_ && ws->isApMode ? "Wi-Fi" : "Web") : nullptr;
            uikit::drawQrCard(canvas, font, qrArea, payload, qrCaption, invertQr);
        }

        const uint16_t infoW = static_cast<uint16_t>(divX > marginX * 2 + 16 ? divX - marginX * 2 : 16);
        const uint8_t prevPx = font.pixelSize();
        font.setTargetPixelSize(12);

        // High-contrast inverted mode header strip with Lucide icon. Balance the left info block
        // vertically against the centered QR code, reserving space for the bottom hint strip.
        const int16_t badgeH = large ? 22 : 18;
        const int16_t medH = static_cast<int16_t>(
            gfx::displayNumeralsHeight(gfx::DisplayNumeralSize::kMedium));
        const int16_t infoBlockH = static_cast<int16_t>(
            badgeH + (large ? 14 : 6) + (large ? 22 : 15) + (large ? 26 : 18) + (large ? 16 : 0) + medH);
        const int16_t bandBottom = static_cast<int16_t>(viewport.h - (large ? 34 : 24));
        const int16_t availableInfoH = static_cast<int16_t>(bandBottom - content.y);
        const int16_t infoOffsetY = availableInfoH > infoBlockH ? (availableInfoH - infoBlockH) / 2 : 0;
        int16_t cy = static_cast<int16_t>(content.y + infoOffsetY);
        const core::Rect badgeRect{marginX, cy, static_cast<int16_t>(infoW), badgeH};
        canvas.fillRect(badgeRect, true);
        const uint8_t* modeIcon = (showWifiQr_ && ws->isApMode) ? gfx::icons::kWifi16 : gfx::icons::kLink16;
        canvas.drawBitmap1BppProgmem(static_cast<int16_t>(badgeRect.x + 4),
                                     static_cast<int16_t>(badgeRect.y + (badgeH - 16) / 2),
                                     modeIcon, 16, 16, false);
        const char* modeBadge = ws->isApMode
                                    ? tr(lang, showWifiQr_ ? StrId::kTransferQrWifi : StrId::kTransferQrWebAp)
                                    : tr(lang, StrId::kTransferQrWebSta);
        if (infoW > 28) {
            font.drawTextEllipsis(canvas, static_cast<int16_t>(badgeRect.x + 24),
                                  static_cast<int16_t>(badgeRect.y + (badgeH - 12) / 2),
                                  static_cast<uint16_t>(infoW - 28), modeBadge, false);
        }
        cy = static_cast<int16_t>(cy + badgeH + (large ? 14 : 6));

        char line[96];
        INKSLIP_SNPRINTF_P(line, sizeof(line), INKSLIP_PSTR("%s: %s"),
                           tr(lang, ws->isApMode ? StrId::kTransferApLabel : StrId::kTransferLanLabel),
                           ws->isApMode ? ws->apSsid : ws->staIp);
        font.drawTextEllipsis(canvas, marginX, cy, infoW, line, true);
        cy = static_cast<int16_t>(cy + (large ? 22 : 15));

        font.drawTextEllipsis(canvas, marginX, cy, infoW, ws->url, true);
        cy = static_cast<int16_t>(cy + (large ? 26 : 18));

        // Grouped 6-digit Pairing PIN rendered in bold display numerals for instant scanning.
        char pinFmt[16]{};
        if (std::strlen(ws->pairingPin) == 6u) {
            std::snprintf(pinFmt, sizeof(pinFmt), "%.3s %.3s", ws->pairingPin, ws->pairingPin + 3);
        } else {
            std::snprintf(pinFmt, sizeof(pinFmt), "%s", ws->pairingPin);
        }
        const char* pinLbl = tr(lang, StrId::kTransferPinLabel);
        const uint16_t lblW = font.measureText(pinLbl);
        const uint16_t pinW = gfx::measureDisplayNumerals(pinFmt, gfx::DisplayNumeralSize::kMedium);
        if (large) {
            font.drawText(canvas, marginX, cy, pinLbl, true);
            cy = static_cast<int16_t>(cy + 16);
            gfx::drawDisplayNumerals(canvas, marginX, cy, pinFmt, gfx::DisplayNumeralSize::kMedium, true);
            cy = static_cast<int16_t>(cy + medH);
        } else if (static_cast<uint16_t>(lblW + 8u + pinW) <= infoW) {
            font.drawText(canvas, marginX, static_cast<int16_t>(cy + medH - 12), pinLbl, true);
            gfx::drawDisplayNumerals(canvas, static_cast<int16_t>(marginX + static_cast<int16_t>(lblW) + 8),
                                     cy, pinFmt, gfx::DisplayNumeralSize::kMedium, true);
            cy = static_cast<int16_t>(cy + medH);
        } else {
            std::snprintf(line, sizeof(line), "%s: %s", pinLbl, pinFmt);
            font.drawTextEllipsis(canvas, marginX, cy, infoW, line, true);
            cy = static_cast<int16_t>(cy + 14);
        }

        const int16_t hintY = static_cast<int16_t>(viewport.h - (large ? 22 : 15));
        if (hintY > cy + 8) {
            canvas.drawDottedHLine(marginX, static_cast<int16_t>(hintY - 4),
                                   static_cast<int16_t>(infoW), 2, true);
            font.drawTextEllipsis(canvas, marginX, hintY, infoW,
                                  tr(lang, ws->isApMode ? StrId::kTransferSwitchHint : StrId::kTransferBackHint),
                                  true);
        }
        font.setTargetPixelSize(prevPx);
    }
}


}  // namespace apps
