#!/usr/bin/env python3
"""
Generate InkSlip firmware (C++17 + ESP8266 PROGMEM) and Web Console (TypeScript)
localization files from the unified JSON catalogs in locales/*.json.

Usage:
    python tools/gen_i18n.py          # Validate and generate outputs
    python tools/gen_i18n.py --check  # Validate and verify committed outputs are up to date
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from typing import Any

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
LOCALES_DIR = REPO_ROOT / "locales"
FW_I18N_H = REPO_ROOT / "firmware" / "lib" / "ui" / "i18n.h"
FW_I18N_CPP = REPO_ROOT / "firmware" / "lib" / "ui" / "i18n.cpp"
WEB_I18N_GEN = REPO_ROOT / "web" / "src" / "i18n_generated.ts"

TR_SLOT_BYTES = 96
TR_SLOT_COUNT = 8

FORBIDDEN_MIDDLE_DOTS = {
    "\u00B7": "U+00B7",
    "\u2022": "U+2022",
    "\u2027": "U+2027",
    "\u2219": "U+2219",
    "\u30FB": "U+30FB",
    "\uFF65": "U+FF65",
}

WEATHER_COND_KEYS = [
    "clear",
    "cloudy",
    "overcast",
    "fog",
    "drizzle",
    "rain",
    "heavyRain",
    "snow",
    "showers",
    "snowShowers",
    "storm",
    "windy",
]

WEATHER_DAY_KEYS = ["today", "tomorrow", "day3"]

LUNAR_FESTIVAL_KEYS = [
    "eve",
    "spring",
    "lantern",
    "dragonBoat",
    "qixi",
    "midAutumn",
    "doubleNinth",
]

PRINTF_SPEC_RE = re.compile(r"%(?:%|[-+ #0]*\d*(?:\.\d+)?[hlL]*[diuoxXfFeEgGaAcspn])")
TEMPLATE_VAR_RE = re.compile(r"\{([a-zA-Z_][a-zA-Z0-9_]*)\}")
LOCALE_CODE_RE = re.compile(r"^[A-Za-z]{2,3}(?:-[A-Za-z0-9]{2,4})*$")


def extract_printf_specs(text: str) -> list[str]:
    return [m.group(0) for m in PRINTF_SPEC_RE.finditer(text) if m.group(0) != "%%"]


def check_no_middle_dots(obj: Any, path: str, errors: list[str]) -> None:
    if isinstance(obj, str):
        for ch, code in FORBIDDEN_MIDDLE_DOTS.items():
            if ch in obj:
                errors.append(f"{path}: contains forbidden middle-dot character {code}")
    elif isinstance(obj, list):
        for idx, item in enumerate(obj):
            check_no_middle_dots(item, f"{path}[{idx}]", errors)
    elif isinstance(obj, dict):
        for k, v in obj.items():
            check_no_middle_dots(v, f"{path}.{k}", errors)


def check_slot_size(text: str, path: str, errors: list[str]) -> None:
    encoded = text.encode("utf-8")
    if len(encoded) >= TR_SLOT_BYTES:
        errors.append(
            f"{path}: UTF-8 byte length {len(encoded)} >= TR_SLOT_BYTES ({TR_SLOT_BYTES})"
        )


def c_escape(text: str) -> str:
    out: list[str] = ['"']
    for ch in text:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


def ts_escape_str(text: str) -> str:
    return json.dumps(text, ensure_ascii=False)


def ts_template_literal(template: str, param_types: dict[str, str]) -> str:
    def repl(match: re.Match[str]) -> str:
        var = match.group(1)
        if var == "glyphs" and param_types.get(var) == "number":
            return "${glyphs.toLocaleString()}"
        return f"${{{var}}}"

    escaped = template.replace("\\", "\\\\").replace("`", "\\`").replace("${", "\\${")
    rendered = TEMPLATE_VAR_RE.sub(repl, escaped)
    return f"`{rendered}`"


def load_locales() -> list[tuple[pathlib.Path, dict[str, Any]]]:
    files = sorted(LOCALES_DIR.glob("*.json"))
    if not files:
        raise RuntimeError(f"No locale JSON files found in {LOCALES_DIR}")
    loaded: list[tuple[pathlib.Path, dict[str, Any]]] = []
    for f in files:
        data = json.loads(f.read_text(encoding="utf-8"))
        loaded.append((f, data))

    def sort_key(item: tuple[pathlib.Path, dict[str, Any]]) -> tuple[int, int, str]:
        meta = item[1].get("_meta", {})
        code = str(meta.get("code", ""))
        legacy = int(meta.get("legacyLangId", 255))
        return (0 if code == "zh-CN" else 1, legacy, code)

    loaded.sort(key=sort_key)
    return loaded


def validate_locales(locales: list[tuple[pathlib.Path, dict[str, Any]]]) -> list[str]:
    errors: list[str] = []
    seen_codes: set[str] = set()
    seen_enums: set[str] = set()

    for path, data in locales:
        check_no_middle_dots(data, path.name, errors)
        meta = data.get("_meta")
        if not isinstance(meta, dict):
            errors.append(f"{path.name}: missing _meta object")
            continue
        code = meta.get("code", "")
        enum_name = meta.get("enumName", "")
        native_name = meta.get("nativeName", "")
        short_label = meta.get("shortLabel", "")
        if not isinstance(code, str) or not LOCALE_CODE_RE.match(code) or len(code.encode("ascii")) >= 8:
            errors.append(f"{path.name}: invalid _meta.code {code!r} (must match BCP-47 and <8 bytes)")
        if code != path.stem:
            errors.append(f"{path.name}: filename stem {path.stem!r} != _meta.code {code!r}")
        if code in seen_codes:
            errors.append(f"{path.name}: duplicate _meta.code {code!r}")
        seen_codes.add(code)
        if not isinstance(enum_name, str) or not re.match(r"^k[A-Z][A-Za-z0-9]*$", enum_name):
            errors.append(f"{path.name}: invalid _meta.enumName {enum_name!r}")
        if enum_name in seen_enums:
            errors.append(f"{path.name}: duplicate _meta.enumName {enum_name!r}")
        seen_enums.add(enum_name)
        check_slot_size(str(native_name), f"{path.name}._meta.nativeName", errors)
        if not isinstance(short_label, str) or not short_label:
            errors.append(f"{path.name}: missing _meta.shortLabel")
        if not isinstance(meta.get("showLunar"), bool):
            errors.append(f"{path.name}: _meta.showLunar must be boolean")

    ref_path, ref = locales[0]
    ref_fw_keys = list(ref["firmware"]["strings"].keys())
    ref_web_str_keys = list(ref["web"]["strings"].keys())
    ref_web_tpl_keys = list(ref["web"]["templates"].keys())

    for path, data in locales:
        # shared.weather
        cond = data["shared"]["weather"]["cond"]
        if list(cond.keys()) != WEATHER_COND_KEYS:
            errors.append(f"{path.name}: shared.weather.cond keys must be {WEATHER_COND_KEYS}")
        for k, v in cond.items():
            check_slot_size(v, f"{path.name}.shared.weather.cond.{k}", errors)

        day = data["shared"]["weather"]["day"]
        if list(day.keys()) != WEATHER_DAY_KEYS:
            errors.append(f"{path.name}: shared.weather.day keys must be {WEATHER_DAY_KEYS}")
        for k, v in day.items():
            check_slot_size(v, f"{path.name}.shared.weather.day.{k}", errors)

        # firmware.strings
        fw_strs = data["firmware"]["strings"]
        if set(fw_strs.keys()) != set(ref_fw_keys):
            missing = sorted(set(ref_fw_keys) - set(fw_strs.keys()))
            extra = sorted(set(fw_strs.keys()) - set(ref_fw_keys))
            errors.append(f"{path.name}: firmware.strings mismatch (missing={missing}, extra={extra})")
        else:
            for k in ref_fw_keys:
                v = fw_strs[k]
                check_slot_size(v, f"{path.name}.firmware.strings.{k}", errors)
                if extract_printf_specs(v) != extract_printf_specs(ref["firmware"]["strings"][k]):
                    errors.append(
                        f"{path.name}.firmware.strings.{k}: printf specifiers "
                        f"{extract_printf_specs(v)} != {extract_printf_specs(ref['firmware']['strings'][k])}"
                    )

        # firmware.weekdays
        wd = data["firmware"]["weekdays"]
        if not isinstance(wd, list) or len(wd) != 7:
            errors.append(f"{path.name}: firmware.weekdays must have 7 items")
        else:
            for idx, item in enumerate(wd):
                check_slot_size(item, f"{path.name}.firmware.weekdays[{idx}]", errors)

        # firmware.duration
        dur = data["firmware"]["duration"]
        for k in ("minutesFmt", "hoursMinutesFmt"):
            if k not in dur:
                errors.append(f"{path.name}: firmware.duration missing {k}")
            else:
                check_slot_size(dur[k], f"{path.name}.firmware.duration.{k}", errors)
                if extract_printf_specs(dur[k]) != extract_printf_specs(ref["firmware"]["duration"][k]):
                    errors.append(f"{path.name}.firmware.duration.{k}: printf specifiers mismatch")

        # firmware.lunar
        lunar = data["firmware"]["lunar"]
        check_slot_size(lunar["leapPrefix"], f"{path.name}.firmware.lunar.leapPrefix", errors)
        if list(lunar["festivals"].keys()) != LUNAR_FESTIVAL_KEYS:
            errors.append(f"{path.name}: firmware.lunar.festivals keys must be {LUNAR_FESTIVAL_KEYS}")
        for k, v in lunar["festivals"].items():
            check_slot_size(v, f"{path.name}.firmware.lunar.festivals.{k}", errors)
        if len(lunar["months"]) != 12:
            errors.append(f"{path.name}: firmware.lunar.months must have 12 items")
        for idx, item in enumerate(lunar["months"]):
            check_slot_size(item, f"{path.name}.firmware.lunar.months[{idx}]", errors)
        if len(lunar["days"]) != 30:
            errors.append(f"{path.name}: firmware.lunar.days must have 30 items")
        for idx, item in enumerate(lunar["days"]):
            check_slot_size(item, f"{path.name}.firmware.lunar.days[{idx}]", errors)

        # firmware.sampleBook
        sb = data["firmware"]["sampleBook"]
        check_slot_size(sb["title"], f"{path.name}.firmware.sampleBook.title", errors)
        if not isinstance(sb.get("body"), str) or not sb["body"].strip():
            errors.append(f"{path.name}: firmware.sampleBook.body must be non-empty string")
        fl = sb.get("fallbackLines")
        if not isinstance(fl, list) or len(fl) != 5:
            errors.append(f"{path.name}: firmware.sampleBook.fallbackLines must have 5 lines")
        else:
            for idx, line in enumerate(fl):
                check_slot_size(line, f"{path.name}.firmware.sampleBook.fallbackLines[{idx}]", errors)

        # web.strings
        w_strs = data["web"]["strings"]
        if set(w_strs.keys()) != set(ref_web_str_keys):
            missing = sorted(set(ref_web_str_keys) - set(w_strs.keys()))
            extra = sorted(set(w_strs.keys()) - set(ref_web_str_keys))
            errors.append(f"{path.name}: web.strings mismatch (missing={missing}, extra={extra})")

        # web.templates
        w_tpls = data["web"]["templates"]
        if set(w_tpls.keys()) != set(ref_web_tpl_keys):
            missing = sorted(set(ref_web_tpl_keys) - set(w_tpls.keys()))
            extra = sorted(set(w_tpls.keys()) - set(ref_web_tpl_keys))
            errors.append(f"{path.name}: web.templates mismatch (missing={missing}, extra={extra})")
        else:
            for k in ref_web_tpl_keys:
                entry = w_tpls[k]
                ref_entry = ref["web"]["templates"][k]
                if entry.get("params") != ref_entry.get("params"):
                    errors.append(f"{path.name}.web.templates.{k}: params mismatch")
                    continue
                declared = {p.split(":")[0] for p in entry["params"]}
                if "template" in entry:
                    used = set(TEMPLATE_VAR_RE.findall(entry["template"]))
                    if not used.issubset(declared):
                        errors.append(f"{path.name}.web.templates.{k}: undeclared vars {used - declared}")
                elif "one" in entry and "other" in entry:
                    for branch in ("one", "other"):
                        used = set(TEMPLATE_VAR_RE.findall(entry[branch]))
                        if not used.issubset(declared):
                            errors.append(
                                f"{path.name}.web.templates.{k}.{branch}: undeclared vars {used - declared}"
                            )
                else:
                    errors.append(f"{path.name}.web.templates.{k}: must define 'template' or 'one'+'other'")

    return errors


def generate_fw_header(locales: list[tuple[pathlib.Path, dict[str, Any]]]) -> str:
    ref = locales[0][1]
    fw_keys = list(ref["firmware"]["strings"].keys())

    lines = [
        "// Auto-generated by tools/gen_i18n.py from locales/*.json.",
        "// Do not edit by hand; edit locales/*.json and run `python tools/gen_i18n.py`.",
        "#pragma once",
        "",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace ui {",
        "",
        "enum class Lang : uint8_t {",
    ]
    for idx, (_, data) in enumerate(locales):
        meta = data["_meta"]
        lines.append(f"    {meta['enumName']} = {idx},")
    lines.append(f"    kCount = {len(locales)},")
    lines.append("};")
    lines.append("")
    lines.append("enum class LunarFestival : uint8_t {")
    for idx, key in enumerate(LUNAR_FESTIVAL_KEYS):
        camel = "k" + key[0].upper() + key[1:]
        lines.append(f"    {camel} = {idx},")
    lines.append(f"    kCount = {len(LUNAR_FESTIVAL_KEYS)},")
    lines.append("};")
    lines.append("")
    lines.append("enum class StrId : uint16_t {")
    for idx, key in enumerate(fw_keys):
        suffix = " = 0" if idx == 0 else ""
        lines.append(f"    {key}{suffix},")
    lines.append("    kCount,")
    lines.append("};")
    lines.append("")
    lines.extend([
        "Lang langFromLocale(const char* locale);",
        "Lang langFromConfig(uint8_t rawLegacyId);",
        "bool isSupportedLocale(const char* locale, Lang* out = nullptr);",
        "const char* localeCode(Lang lang);",
        "const char* localeNativeName(Lang lang);",
        "bool localeShowLunar(Lang lang);",
        "uint8_t localeLegacyId(Lang lang);",
        "Lang nextLang(Lang lang);",
        "",
        "const char* tr(Lang lang, StrId id);",
        "const char* weekdayName(Lang lang, uint8_t weekday0Sun);",
        "const char* weatherConditionName(Lang lang, uint8_t condCode);",
        "const char* weatherDaySlotName(Lang lang, uint8_t daySlot);",
        "const char* durationMinutesFmt(Lang lang);",
        "const char* durationHoursMinutesFmt(Lang lang);",
        "",
        "const char* lunarLeapPrefix(Lang lang);",
        "const char* lunarFestivalName(Lang lang, LunarFestival festival);",
        "const char* lunarMonthName(Lang lang, uint8_t month1To12);",
        "const char* lunarDayName(Lang lang, uint8_t day1To30);",
        "",
        "const char* sampleBookTitle(Lang lang);",
        "const char* sampleBookBodyRaw(Lang lang, size_t* outByteLen = nullptr);",
        "size_t readSampleBookBody(Lang lang, uint32_t offset, uint8_t* dst, size_t len);",
        "const char* sampleFallbackLine(Lang lang, uint8_t lineIndex);",
        "",
        "}  // namespace ui",
        "",
    ])
    return "\n".join(lines)


def generate_fw_source(locales: list[tuple[pathlib.Path, dict[str, Any]]]) -> str:
    ref = locales[0][1]
    fw_keys = list(ref["firmware"]["strings"].keys())
    lang_count = len(locales)

    lines = [
        "// Auto-generated by tools/gen_i18n.py from locales/*.json.",
        "// Do not edit by hand; edit locales/*.json and run `python tools/gen_i18n.py`.",
        '#include "i18n.h"',
        "",
        "#include <cctype>",
        "#include <cstring>",
        "",
        "#if defined(FIRMWARE_TARGET_ESP8266)",
        "#include <pgmspace.h>",
        "#define I18N_PROGMEM PROGMEM",
        "#else",
        "#define I18N_PROGMEM",
        "#endif",
        "",
        "namespace ui {",
        "",
        "namespace {",
        "",
        f"constexpr size_t kLangCount = {lang_count}u;",
        f"constexpr size_t kStrCount = static_cast<size_t>(StrId::kCount);",
        f"constexpr size_t kWeatherCondCount = {len(WEATHER_COND_KEYS)}u;",
        f"constexpr size_t kWeatherDayCount = {len(WEATHER_DAY_KEYS)}u;",
        f"constexpr size_t kLunarFestCount = {len(LUNAR_FESTIVAL_KEYS)}u;",
        "",
        "size_t langIdx(Lang lang) {",
        "    const size_t idx = static_cast<size_t>(lang);",
        "    return (idx < kLangCount) ? idx : 0u;",
        "}",
        "",
        "bool eqIgnoreCase(const char* a, const char* b) {",
        "    if (!a || !b) return false;",
        "    while (*a && *b) {",
        "        char ca = *a;",
        "        char cb = *b;",
        "        if (ca == '_') ca = '-';",
        "        if (cb == '_') cb = '-';",
        "        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');",
        "        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');",
        "        if (ca != cb) return false;",
        "        ++a;",
        "        ++b;",
        "    }",
        "    return *a == '\\0' && *b == '\\0';",
        "}",
        "",
        "bool startsWithPrimary(const char* locale, const char* primary) {",
        "    if (!locale || !primary) return false;",
        "    while (*primary) {",
        "        char ca = *locale;",
        "        char cb = *primary;",
        "        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');",
        "        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');",
        "        if (ca != cb) return false;",
        "        ++locale;",
        "        ++primary;",
        "    }",
        "    return *locale == '\\0' || *locale == '-' || *locale == '_';",
        "}",
        "",
        "#if defined(FIRMWARE_TARGET_ESP8266)",
        f"constexpr size_t kTrSlotCount = {TR_SLOT_COUNT}u;",
        f"constexpr size_t kTrSlotBytes = {TR_SLOT_BYTES}u;",
        "char g_trSlots[kTrSlotCount][kTrSlotBytes];",
        "uint8_t g_trSlotNext = 0u;",
        "",
        "const char* readProgmemStr(const char* const* ptrAddr) {",
        "    const char* pgmPtr = reinterpret_cast<const char*>(pgm_read_ptr(ptrAddr));",
        "    if (!pgmPtr) return \"\";",
        "    char* dst = g_trSlots[g_trSlotNext];",
        "    g_trSlotNext = static_cast<uint8_t>((g_trSlotNext + 1u) % kTrSlotCount);",
        "    strncpy_P(dst, pgmPtr, kTrSlotBytes - 1u);",
        "    dst[kTrSlotBytes - 1u] = '\\0';",
        "    return dst;",
        "}",
        "#else",
        "const char* readProgmemStr(const char* const* ptrAddr) {",
        "    return (*ptrAddr) ? (*ptrAddr) : \"\";",
        "}",
        "#endif",
        "",
        "// Locale metadata",
        "const char* const kLocaleCodes[kLangCount] = {",
    ]
    for _, data in locales:
        lines.append(f"    {c_escape(data['_meta']['code'])},")
    lines.append("};")
    lines.append("const char* const kLocalePrimaries[kLangCount] = {")
    for _, data in locales:
        primary = data["_meta"]["code"].split("-")[0]
        lines.append(f"    {c_escape(primary)},")
    lines.append("};")
    lines.append("const bool kLocaleShowLunar[kLangCount] = {")
    for _, data in locales:
        lines.append(f"    {'true' if data['_meta']['showLunar'] else 'false'},")
    lines.append("};")
    lines.append("const uint8_t kLocaleLegacyIds[kLangCount] = {")
    for _, data in locales:
        lines.append(f"    {int(data['_meta']['legacyLangId'])}u,")
    lines.append("};")
    lines.append("")

    # Emit PROGMEM string pools
    def emit_string_table(prefix: str, rows: list[list[str]], table_name: str, row_dim: str) -> None:
        for r_idx, row in enumerate(rows):
            for c_idx, val in enumerate(row):
                lines.append(f"const char {prefix}_{r_idx}_{c_idx}[] I18N_PROGMEM = {c_escape(val)};")
        lines.append(f"const char* const {table_name}[{row_dim}][kLangCount] I18N_PROGMEM = {{")
        for r_idx in range(len(rows)):
            ptrs = ", ".join(f"{prefix}_{r_idx}_{c_idx}" for c_idx in range(lang_count))
            lines.append(f"    {{{ptrs}}},")
        lines.append("};")
        lines.append("")

    def emit_1d_lang_table(prefix: str, vals: list[str], table_name: str) -> None:
        for c_idx, val in enumerate(vals):
            lines.append(f"const char {prefix}_{c_idx}[] I18N_PROGMEM = {c_escape(val)};")
        ptrs = ", ".join(f"{prefix}_{c_idx}" for c_idx in range(lang_count))
        lines.append(f"const char* const {table_name}[kLangCount] I18N_PROGMEM = {{{ptrs}}};")
        lines.append("")

    emit_1d_lang_table("kNative", [d["_meta"]["nativeName"] for _, d in locales], "kLocaleNativeNames")

    # Main StrId table
    str_rows = [[d["firmware"]["strings"][k] for _, d in locales] for k in fw_keys]
    emit_string_table("kS", str_rows, "kStrings", "kStrCount")

    # Weekdays
    wd_rows = [[d["firmware"]["weekdays"][i] for _, d in locales] for i in range(7)]
    emit_string_table("kWd", wd_rows, "kWeekdays", "7")

    # Weather conditions
    wc_rows = [[d["shared"]["weather"]["cond"][k] for _, d in locales] for k in WEATHER_COND_KEYS]
    emit_string_table("kWc", wc_rows, "kWeatherConds", "kWeatherCondCount")

    # Weather day slots
    wday_rows = [[d["shared"]["weather"]["day"][k] for _, d in locales] for k in WEATHER_DAY_KEYS]
    emit_string_table("kWday", wday_rows, "kWeatherDays", "kWeatherDayCount")

    # Duration formats
    emit_1d_lang_table("kDurM", [d["firmware"]["duration"]["minutesFmt"] for _, d in locales], "kDurMinFmts")
    emit_1d_lang_table("kDurHm", [d["firmware"]["duration"]["hoursMinutesFmt"] for _, d in locales], "kDurHourMinFmts")

    # Lunar
    emit_1d_lang_table("kLunLeap", [d["firmware"]["lunar"]["leapPrefix"] for _, d in locales], "kLunarLeapPrefixes")
    lf_rows = [[d["firmware"]["lunar"]["festivals"][k] for _, d in locales] for k in LUNAR_FESTIVAL_KEYS]
    emit_string_table("kLf", lf_rows, "kLunarFestivals", "kLunarFestCount")
    lm_rows = [[d["firmware"]["lunar"]["months"][i] for _, d in locales] for i in range(12)]
    emit_string_table("kLm", lm_rows, "kLunarMonths", "12")
    ld_rows = [[d["firmware"]["lunar"]["days"][i] for _, d in locales] for i in range(30)]
    emit_string_table("kLd", ld_rows, "kLunarDays", "30")

    # Sample book title, fallback lines, and PROGMEM body
    emit_1d_lang_table("kSbTitle", [d["firmware"]["sampleBook"]["title"] for _, d in locales], "kSampleTitles")
    sb_fb_rows = [[d["firmware"]["sampleBook"]["fallbackLines"][i] for _, d in locales] for i in range(5)]
    emit_string_table("kSbFb", sb_fb_rows, "kSampleFallbackLines", "5")

    body_lens: list[int] = []
    for c_idx, (_, d) in enumerate(locales):
        body = d["firmware"]["sampleBook"]["body"]
        body_lens.append(len(body.encode("utf-8")))
        lines.append(f"const char kSbBody_{c_idx}[] I18N_PROGMEM = {c_escape(body)};")
    ptrs = ", ".join(f"kSbBody_{c_idx}" for c_idx in range(lang_count))
    lines.append(f"const char* const kSampleBodies[kLangCount] = {{{ptrs}}};")
    lens_str = ", ".join(f"{n}u" for n in body_lens)
    lines.append(f"const size_t kSampleBodyLens[kLangCount] = {{{lens_str}}};")
    lines.append("")

    lines.extend([
        "}  // namespace",
        "",
        "bool isSupportedLocale(const char* locale, Lang* out) {",
        "    if (!locale || locale[0] == '\\0') return false;",
        "    for (size_t i = 0; i < kLangCount; ++i) {",
        "        if (eqIgnoreCase(locale, kLocaleCodes[i])) {",
        "            if (out) *out = static_cast<Lang>(i);",
        "            return true;",
        "        }",
        "    }",
        "    for (size_t i = 0; i < kLangCount; ++i) {",
        "        if (startsWithPrimary(locale, kLocalePrimaries[i])) {",
        "            if (out) *out = static_cast<Lang>(i);",
        "            return true;",
        "        }",
        "    }",
        "    return false;",
        "}",
        "",
        "Lang langFromLocale(const char* locale) {",
        "    Lang matched = Lang::kZhCn;",
        "    return isSupportedLocale(locale, &matched) ? matched : Lang::kZhCn;",
        "}",
        "",
        "Lang langFromConfig(uint8_t rawLegacyId) {",
        "    for (size_t i = 0; i < kLangCount; ++i) {",
        "        if (kLocaleLegacyIds[i] == rawLegacyId) return static_cast<Lang>(i);",
        "    }",
        "    return Lang::kZhCn;",
        "}",
        "",
        "const char* localeCode(Lang lang) {",
        "    return kLocaleCodes[langIdx(lang)];",
        "}",
        "",
        "const char* localeNativeName(Lang lang) {",
        "    return readProgmemStr(&kLocaleNativeNames[langIdx(lang)]);",
        "}",
        "",
        "bool localeShowLunar(Lang lang) {",
        "    return kLocaleShowLunar[langIdx(lang)];",
        "}",
        "",
        "uint8_t localeLegacyId(Lang lang) {",
        "    return kLocaleLegacyIds[langIdx(lang)];",
        "}",
        "",
        "Lang nextLang(Lang lang) {",
        "    return static_cast<Lang>((langIdx(lang) + 1u) % kLangCount);",
        "}",
        "",
        "const char* tr(Lang lang, StrId id) {",
        "    const size_t idx = static_cast<size_t>(id);",
        "    if (idx >= kStrCount) return \"\";",
        "    return readProgmemStr(&kStrings[idx][langIdx(lang)]);",
        "}",
        "",
        "const char* weekdayName(Lang lang, uint8_t weekday0Sun) {",
        "    if (weekday0Sun >= 7u) return \"\";",
        "    return readProgmemStr(&kWeekdays[weekday0Sun][langIdx(lang)]);",
        "}",
        "",
        "const char* weatherConditionName(Lang lang, uint8_t condCode) {",
        "    if (condCode == 0u || condCode > kWeatherCondCount) return \"\";",
        "    return readProgmemStr(&kWeatherConds[condCode - 1u][langIdx(lang)]);",
        "}",
        "",
        "const char* weatherDaySlotName(Lang lang, uint8_t daySlot) {",
        "    if (daySlot == 0u || daySlot > kWeatherDayCount) return \"\";",
        "    return readProgmemStr(&kWeatherDays[daySlot - 1u][langIdx(lang)]);",
        "}",
        "",
        "const char* durationMinutesFmt(Lang lang) {",
        "    return readProgmemStr(&kDurMinFmts[langIdx(lang)]);",
        "}",
        "",
        "const char* durationHoursMinutesFmt(Lang lang) {",
        "    return readProgmemStr(&kDurHourMinFmts[langIdx(lang)]);",
        "}",
        "",
        "const char* lunarLeapPrefix(Lang lang) {",
        "    return readProgmemStr(&kLunarLeapPrefixes[langIdx(lang)]);",
        "}",
        "",
        "const char* lunarFestivalName(Lang lang, LunarFestival festival) {",
        "    const size_t idx = static_cast<size_t>(festival);",
        "    if (idx >= kLunarFestCount) return \"\";",
        "    return readProgmemStr(&kLunarFestivals[idx][langIdx(lang)]);",
        "}",
        "",
        "const char* lunarMonthName(Lang lang, uint8_t month1To12) {",
        "    if (month1To12 < 1u || month1To12 > 12u) return \"\";",
        "    return readProgmemStr(&kLunarMonths[month1To12 - 1u][langIdx(lang)]);",
        "}",
        "",
        "const char* lunarDayName(Lang lang, uint8_t day1To30) {",
        "    if (day1To30 < 1u || day1To30 > 30u) return \"\";",
        "    return readProgmemStr(&kLunarDays[day1To30 - 1u][langIdx(lang)]);",
        "}",
        "",
        "const char* sampleBookTitle(Lang lang) {",
        "    return readProgmemStr(&kSampleTitles[langIdx(lang)]);",
        "}",
        "",
        "const char* sampleBookBodyRaw(Lang lang, size_t* outByteLen) {",
        "    const size_t idx = langIdx(lang);",
        "    if (outByteLen) *outByteLen = kSampleBodyLens[idx];",
        "    return kSampleBodies[idx];",
        "}",
        "",
        "size_t readSampleBookBody(Lang lang, uint32_t offset, uint8_t* dst, size_t len) {",
        "    const size_t idx = langIdx(lang);",
        "    const size_t total = kSampleBodyLens[idx];",
        "    if (!dst || offset >= total || len == 0u) return 0u;",
        "    const size_t avail = total - offset;",
        "    const size_t take = (len < avail) ? len : avail;",
        "#if defined(FIRMWARE_TARGET_ESP8266)",
        "    memcpy_P(dst, kSampleBodies[idx] + offset, take);",
        "#else",
        "    std::memcpy(dst, kSampleBodies[idx] + offset, take);",
        "#endif",
        "    return take;",
        "}",
        "",
        "const char* sampleFallbackLine(Lang lang, uint8_t lineIndex) {",
        "    if (lineIndex >= 5u) return \"\";",
        "    return readProgmemStr(&kSampleFallbackLines[lineIndex][langIdx(lang)]);",
        "}",
        "",
        "}  // namespace ui",
        "",
    ])
    return "\n".join(lines)


def generate_web_ts(locales: list[tuple[pathlib.Path, dict[str, Any]]]) -> str:
    ref = locales[0][1]
    web_str_keys = list(ref["web"]["strings"].keys())
    web_tpl_keys = list(ref["web"]["templates"].keys())
    locale_codes = [d["_meta"]["code"] for _, d in locales]

    lines = [
        "// Auto-generated by tools/gen_i18n.py from locales/*.json.",
        "// Do not edit by hand; edit locales/*.json and run `python tools/gen_i18n.py`.",
        "",
        "export type LocaleCode = " + " | ".join(ts_escape_str(c) for c in locale_codes) + ";",
        "",
        "export interface LocaleInfo {",
        "  readonly code: LocaleCode;",
        "  readonly nativeName: string;",
        "  readonly shortLabel: string;",
        "  readonly showLunar: boolean;",
        "  readonly legacyId: number;",
        "}",
        "",
        f"export const DEFAULT_LOCALE: LocaleCode = {ts_escape_str(locale_codes[0])};",
        "",
        "export const SUPPORTED_LOCALES: readonly LocaleInfo[] = [",
    ]
    for _, d in locales:
        m = d["_meta"]
        lines.append(
            "  {"
            f" code: {ts_escape_str(m['code'])},"
            f" nativeName: {ts_escape_str(m['nativeName'])},"
            f" shortLabel: {ts_escape_str(m['shortLabel'])},"
            f" showLunar: {'true' if m['showLunar'] else 'false'},"
            f" legacyId: {int(m['legacyLangId'])}"
            " },"
        )
    lines.append("] as const;")
    lines.append("")
    lines.append("export type WeatherCondKey = " + " | ".join(ts_escape_str(k) for k in WEATHER_COND_KEYS) + ";")
    lines.append("export type WeatherDayKey = " + " | ".join(ts_escape_str(k) for k in WEATHER_DAY_KEYS) + ";")
    lines.append("")
    lines.append("// Index + 1 matches firmware services::WeatherCondCode (0 = custom text).")
    lines.append(
        "export const WEATHER_COND_KEYS: readonly WeatherCondKey[] = ["
        + ", ".join(ts_escape_str(k) for k in WEATHER_COND_KEYS)
        + "] as const;"
    )
    lines.append("// Index + 1 matches firmware services::WeatherDaySlot (0 = custom label).")
    lines.append(
        "export const WEATHER_DAY_KEYS: readonly WeatherDayKey[] = ["
        + ", ".join(ts_escape_str(k) for k in WEATHER_DAY_KEYS)
        + "] as const;"
    )
    lines.append("")
    lines.append("export interface SharedWeatherMessages {")
    lines.append("  readonly cond: Readonly<Record<WeatherCondKey, string>>;")
    lines.append("  readonly day: Readonly<Record<WeatherDayKey, string>>;")
    lines.append("}")
    lines.append("")
    lines.append("export interface Messages {")
    lines.append("  readonly weather: SharedWeatherMessages;")
    for k in web_str_keys:
        lines.append(f"  readonly {k}: string;")
    for k in web_tpl_keys:
        entry = ref["web"]["templates"][k]
        sig = ", ".join(entry["params"])
        lines.append(f"  readonly {k}: ({sig}) => string;")
    lines.append("}")
    lines.append("")
    lines.append("export const I18N: Record<LocaleCode, Messages> = {")

    for _, d in locales:
        code = d["_meta"]["code"]
        lines.append(f"  {ts_escape_str(code)}: {{")
        lines.append("    weather: {")
        lines.append("      cond: {")
        for ck in WEATHER_COND_KEYS:
            lines.append(f"        {ck}: {ts_escape_str(d['shared']['weather']['cond'][ck])},")
        lines.append("      },")
        lines.append("      day: {")
        for dk in WEATHER_DAY_KEYS:
            lines.append(f"        {dk}: {ts_escape_str(d['shared']['weather']['day'][dk])},")
        lines.append("      },")
        lines.append("    },")

        for k in web_str_keys:
            lines.append(f"    {k}: {ts_escape_str(d['web']['strings'][k])},")

        for k in web_tpl_keys:
            entry = d["web"]["templates"][k]
            param_names = [p.split(":")[0] for p in entry["params"]]
            param_types = {p.split(":")[0]: p.split(":")[1] for p in entry["params"]}
            args = ", ".join(param_names)
            if "template" in entry:
                body = ts_template_literal(entry["template"], param_types)
                lines.append(f"    {k}: ({args}) => {body},")
            else:
                count_var = param_names[0]
                one_body = ts_template_literal(entry["one"], param_types)
                other_body = ts_template_literal(entry["other"], param_types)
                if one_body == other_body:
                    lines.append(f"    {k}: ({args}) => {other_body},")
                else:
                    lines.append(f"    {k}: ({args}) => ({count_var} === 1 ? {one_body} : {other_body}),")

        lines.append("  },")
    lines.append("};")
    lines.append("")
    return "\n".join(lines)


def write_or_check(path: pathlib.Path, content: str, check_only: bool) -> tuple[bool, str]:
    normalized = content.replace("\r\n", "\n")
    existing = path.read_text(encoding="utf-8").replace("\r\n", "\n") if path.is_file() else None
    if check_only:
        if existing != normalized:
            return False, f"Out of date: {path.relative_to(REPO_ROOT)}"
        return True, f"OK: {path.relative_to(REPO_ROOT)}"
    if existing != normalized:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(normalized, encoding="utf-8", newline="\n")
        return True, f"Updated: {path.relative_to(REPO_ROOT)}"
    return True, f"Unchanged: {path.relative_to(REPO_ROOT)}"


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate and validate InkSlip localization files.")
    parser.add_argument("--check", action="store_true", help="Verify generated files match locales/*.json")
    args = parser.parse_args()

    locales = load_locales()
    errors = validate_locales(locales)
    if errors:
        print("[I18N] Validation failed:", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    targets = [
        (FW_I18N_H, generate_fw_header(locales)),
        (FW_I18N_CPP, generate_fw_source(locales)),
        (WEB_I18N_GEN, generate_web_ts(locales)),
    ]

    all_ok = True
    for path, content in targets:
        ok, msg = write_or_check(path, content, args.check)
        print(f"[I18N] {msg}")
        if not ok:
            all_ok = False

    if not all_ok:
        print("[I18N] Run `python tools/gen_i18n.py` to regenerate.", file=sys.stderr)
        return 1

    locale_list = ", ".join(d["_meta"]["code"] for _, d in locales)
    ref = locales[0][1]
    print(
        f"[I18N] Validated {len(locales)} locales ({locale_list}): "
        f"{len(ref['firmware']['strings'])} firmware strings, "
        f"{len(ref['web']['strings']) + len(ref['web']['templates'])} web entries."
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
