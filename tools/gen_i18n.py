#!/usr/bin/env python3
"""
Generate InkSlip v2 firmware (C++17 + ESP8266 PROGMEM) and Web Console (TypeScript)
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
FW_I18N_H = REPO_ROOT / "firmware" / "lib" / "services" / "i18n_generated.h"
FW_I18N_CPP = REPO_ROOT / "firmware" / "lib" / "services" / "i18n_generated.cpp"
WEB_I18N_GEN = REPO_ROOT / "web" / "src" / "generated" / "i18n.ts"

TR_SLOT_BYTES = 64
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
IDENT_RE = re.compile(r"^[a-z][a-zA-Z0-9]*$")


def to_pascal(ident: str) -> str:
    return ident[0].upper() + ident[1:] if ident else ""


def fw_enum_name(group: str, key: str) -> str:
    return "k" + to_pascal(group) + to_pascal(key)


def flatten_fw_strings(fw_strings: dict[str, Any]) -> list[tuple[str, str, str, str]]:
    """Return ordered list of (group, key, enum_name, value) from grouped firmware.strings."""
    rows: list[tuple[str, str, str, str]] = []
    for group, entries in fw_strings.items():
        if not isinstance(entries, dict):
            continue
        for key, val in entries.items():
            if isinstance(val, str):
                rows.append((group, key, fw_enum_name(group, key), val))
    return rows


def collect_web_schema(
    web_obj: dict[str, Any],
) -> tuple[list[tuple[str, str]], list[tuple[str, str, dict[str, Any]]]]:
    """Return (string_keys, template_entries) across grouped web modules."""
    str_keys: list[tuple[str, str]] = []
    tpl_entries: list[tuple[str, str, dict[str, Any]]] = []
    for group, entries in web_obj.items():
        if not isinstance(entries, dict):
            continue
        for key, val in entries.items():
            if isinstance(val, str):
                str_keys.append((group, key))
            elif isinstance(val, dict):
                tpl_entries.append((group, key, val))
    return str_keys, tpl_entries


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

    def sort_key(item: tuple[pathlib.Path, dict[str, Any]]) -> tuple[int, str]:
        meta = item[1].get("_meta", {})
        code = str(meta.get("code", ""))
        return (0 if code == "zh-CN" else 1, code)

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
    ref_fw_groups = ref.get("firmware", {}).get("strings", {})
    if not isinstance(ref_fw_groups, dict):
        errors.append(f"{ref_path.name}: firmware.strings must be a module-grouped object")
        return errors
    ref_web_groups = ref.get("web", {})
    if not isinstance(ref_web_groups, dict):
        errors.append(f"{ref_path.name}: web must be a module-grouped object")
        return errors

    # Validate reference firmware group/key identifiers and flattened enum uniqueness.
    seen_fw_enums: dict[str, str] = {}
    ref_fw_flat: list[tuple[str, str, str]] = []
    for group, entries in ref_fw_groups.items():
        if not IDENT_RE.match(group):
            errors.append(f"{ref_path.name}: invalid firmware.strings group name {group!r}")
        if not isinstance(entries, dict):
            errors.append(f"{ref_path.name}: firmware.strings.{group} must be an object")
            continue
        for key, val in entries.items():
            if not IDENT_RE.match(key):
                errors.append(f"{ref_path.name}: invalid firmware.strings.{group} key {key!r}")
            if not isinstance(val, str):
                errors.append(f"{ref_path.name}: firmware.strings.{group}.{key} must be a string")
                continue
            ename = fw_enum_name(group, key)
            if ename in seen_fw_enums:
                errors.append(
                    f"{ref_path.name}: firmware.strings.{group}.{key} collides with "
                    f"{seen_fw_enums[ename]} on C++ StrId::{ename}"
                )
            seen_fw_enums[ename] = f"{group}.{key}"
            ref_fw_flat.append((group, key, ename))

    # Validate reference web group/key identifiers.
    for group, entries in ref_web_groups.items():
        if not IDENT_RE.match(group):
            errors.append(f"{ref_path.name}: invalid web module name {group!r}")
        if not isinstance(entries, dict):
            errors.append(f"{ref_path.name}: web.{group} must be an object")
            continue
        for key, val in entries.items():
            if not IDENT_RE.match(key):
                errors.append(f"{ref_path.name}: invalid web.{group} key {key!r}")
            if group == "weather" and key in ("cond", "day"):
                errors.append(
                    f"{ref_path.name}: web.weather.{key} collides with shared.weather.{key}"
                )
            if not isinstance(val, (str, dict)):
                errors.append(f"{ref_path.name}: web.{group}.{key} must be a string or template object")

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

        # firmware.strings (module-grouped)
        fw_groups = data["firmware"]["strings"]
        if not isinstance(fw_groups, dict):
            errors.append(f"{path.name}: firmware.strings must be a module-grouped object")
        elif set(fw_groups.keys()) != set(ref_fw_groups.keys()):
            missing = sorted(set(ref_fw_groups.keys()) - set(fw_groups.keys()))
            extra = sorted(set(fw_groups.keys()) - set(ref_fw_groups.keys()))
            errors.append(f"{path.name}: firmware.strings groups mismatch (missing={missing}, extra={extra})")
        else:
            for group, ref_entries in ref_fw_groups.items():
                entries = fw_groups[group]
                if not isinstance(entries, dict):
                    errors.append(f"{path.name}: firmware.strings.{group} must be an object")
                    continue
                if set(entries.keys()) != set(ref_entries.keys()):
                    missing = sorted(set(ref_entries.keys()) - set(entries.keys()))
                    extra = sorted(set(entries.keys()) - set(ref_entries.keys()))
                    errors.append(
                        f"{path.name}: firmware.strings.{group} mismatch (missing={missing}, extra={extra})"
                    )
                    continue
                for k, ref_v in ref_entries.items():
                    v = entries[k]
                    if not isinstance(v, str):
                        errors.append(f"{path.name}.firmware.strings.{group}.{k}: must be a string")
                        continue
                    check_slot_size(v, f"{path.name}.firmware.strings.{group}.{k}", errors)
                    if extract_printf_specs(v) != extract_printf_specs(ref_v):
                        errors.append(
                            f"{path.name}.firmware.strings.{group}.{k}: printf specifiers "
                            f"{extract_printf_specs(v)} != {extract_printf_specs(ref_v)}"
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

        # web (unified module-grouped strings & templates)
        web_groups = data["web"]
        if not isinstance(web_groups, dict):
            errors.append(f"{path.name}: web must be a module-grouped object")
        elif set(web_groups.keys()) != set(ref_web_groups.keys()):
            missing = sorted(set(ref_web_groups.keys()) - set(web_groups.keys()))
            extra = sorted(set(web_groups.keys()) - set(ref_web_groups.keys()))
            errors.append(f"{path.name}: web modules mismatch (missing={missing}, extra={extra})")
        else:
            for group, ref_entries in ref_web_groups.items():
                entries = web_groups[group]
                if not isinstance(entries, dict):
                    errors.append(f"{path.name}: web.{group} must be an object")
                    continue
                if set(entries.keys()) != set(ref_entries.keys()):
                    missing = sorted(set(ref_entries.keys()) - set(entries.keys()))
                    extra = sorted(set(entries.keys()) - set(ref_entries.keys()))
                    errors.append(
                        f"{path.name}: web.{group} mismatch (missing={missing}, extra={extra})"
                    )
                    continue
                for k, ref_entry in ref_entries.items():
                    entry = entries[k]
                    if isinstance(ref_entry, str):
                        if not isinstance(entry, str):
                            errors.append(f"{path.name}.web.{group}.{k}: expected string")
                    elif isinstance(ref_entry, dict):
                        if not isinstance(entry, dict):
                            errors.append(f"{path.name}.web.{group}.{k}: expected template object")
                            continue
                        if entry.get("params") != ref_entry.get("params"):
                            errors.append(f"{path.name}.web.{group}.{k}: params mismatch")
                            continue
                        declared = {p.split(":")[0] for p in entry["params"]}
                        if "template" in entry:
                            used = set(TEMPLATE_VAR_RE.findall(entry["template"]))
                            if not used.issubset(declared):
                                errors.append(
                                    f"{path.name}.web.{group}.{k}: undeclared vars {used - declared}"
                                )
                        elif "one" in entry and "other" in entry:
                            for branch in ("one", "other"):
                                used = set(TEMPLATE_VAR_RE.findall(entry[branch]))
                                if not used.issubset(declared):
                                    errors.append(
                                        f"{path.name}.web.{group}.{k}.{branch}: "
                                        f"undeclared vars {used - declared}"
                                    )
                        else:
                            errors.append(
                                f"{path.name}.web.{group}.{k}: must define 'template' or 'one'+'other'"
                            )

    return errors


def generate_fw_header(locales: list[tuple[pathlib.Path, dict[str, Any]]]) -> str:
    ref = locales[0][1]
    fw_entries = flatten_fw_strings(ref["firmware"]["strings"])
    fw_keys = [ename for _, _, ename, _ in fw_entries]

    lines = [
        "// Auto-generated by tools/gen_i18n.py from locales/*.json.",
        "// Do not edit by hand; edit locales/*.json and run `python tools/gen_i18n.py`.",
        "#pragma once",
        "",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "namespace services::i18n {",
        "",
        "enum class Lang : uint8_t {",
    ]
    for idx, (_, data) in enumerate(locales):
        meta = data["_meta"]
        lines.append(f"    {meta['enumName']} = {idx},")
    lines.append(f"    kCount = {len(locales)},")
    lines.append("};")
    lines.append("")
    lines.extend([
        "inline Lang langFromConfig(uint8_t localeValue) {",
        "    return localeValue < static_cast<uint8_t>(Lang::kCount)",
        "               ? static_cast<Lang>(localeValue)",
        "               : Lang::kZhCn;",
        "}",
        "",
    ])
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
        "bool isSupportedLocale(const char* locale, Lang* out = nullptr);",
        "const char* localeCode(Lang lang);",
        "const char* localeNativeName(Lang lang);",
        "bool localeShowLunar(Lang lang);",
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
        "}  // namespace services::i18n",
        "",
    ])
    return "\n".join(lines)


def generate_fw_source(locales: list[tuple[pathlib.Path, dict[str, Any]]]) -> str:
    ref = locales[0][1]
    fw_entries = flatten_fw_strings(ref["firmware"]["strings"])
    lang_count = len(locales)

    lines = [
        "// Auto-generated by tools/gen_i18n.py from locales/*.json.",
        "// Do not edit by hand; edit locales/*.json and run `python tools/gen_i18n.py`.",
        '#include "i18n_generated.h"',
        "",
        "#include <cstring>",
        '#include "progmem.h"',
        "",
        "#define I18N_PROGMEM INKSLIP_PROGMEM",
        "",
        "namespace services::i18n {",
        "",
        "namespace {",
        "",
        f"constexpr size_t kLangCount = {lang_count}u;",
        "constexpr size_t kStrCount = static_cast<size_t>(StrId::kCount);",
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
        "#if INKSLIP_USE_PROGMEM",
        f"constexpr size_t kTrSlotCount = {TR_SLOT_COUNT}u;",
        f"constexpr size_t kTrSlotBytes = {TR_SLOT_BYTES}u;",
        "char g_trSlots[kTrSlotCount][kTrSlotBytes];",
        "uint8_t g_trSlotNext = 0u;",
        "",
        "const char* readProgmemStr(const char* const* ptrAddr) {",
        "    const char* pgm = reinterpret_cast<const char*>(INKSLIP_PGM_READ_PTR(ptrAddr));",
        "    char* dst = g_trSlots[g_trSlotNext];",
        "    g_trSlotNext = static_cast<uint8_t>((g_trSlotNext + 1u) % kTrSlotCount);",
        "    if (!pgm) {",
        "        dst[0] = '\\0';",
        "        return dst;",
        "    }",
        "    INKSLIP_PGM_STRNCPY(dst, pgm, kTrSlotBytes - 1u);",
        "    dst[kTrSlotBytes - 1u] = '\\0';",
        "    return dst;",
        "}",
        "#else",
        "const char* readProgmemStr(const char* const* ptrAddr) {",
        "    const char* s = *ptrAddr;",
        "    return s ? s : \"\";",
        "}",
        "#endif",
        "",
    ]

    codes = [d["_meta"]["code"] for _, d in locales]
    primaries = [c.split("-")[0].lower() for c in codes]
    show_lunar = ["true" if d["_meta"]["showLunar"] else "false" for _, d in locales]

    lines.append(
        "const char* const kLocaleCodes[kLangCount] = {"
        + ", ".join(c_escape(c) for c in codes)
        + "};"
    )
    lines.append(
        "const char* const kLocalePrimaries[kLangCount] = {"
        + ", ".join(c_escape(p) for p in primaries)
        + "};"
    )
    lines.append(
        "const bool kLocaleShowLunar[kLangCount] = {" + ", ".join(show_lunar) + "};"
    )
    lines.append("")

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
    str_rows = [
        [d["firmware"]["strings"][group][key] for _, d in locales]
        for group, key, _, _ in fw_entries
    ]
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
        "    if (!dst || len == 0u) return 0u;",
        "    const size_t idx = langIdx(lang);",
        "    const size_t total = kSampleBodyLens[idx];",
        "    if (offset >= total) return 0u;",
        "    const size_t avail = total - offset;",
        "    const size_t n = len < avail ? len : avail;",
        "    INKSLIP_PGM_MEMCPY(dst, kSampleBodies[idx] + offset, n);",
        "    return n;",
        "}",
        "",
        "const char* sampleFallbackLine(Lang lang, uint8_t lineIndex) {",
        "    if (lineIndex >= 5u) return \"\";",
        "    return readProgmemStr(&kSampleFallbackLines[lineIndex][langIdx(lang)]);",
        "}",
        "",
        "}  // namespace services::i18n",
        "",
    ])
    return "\n".join(lines)


def generate_web_ts(locales: list[tuple[pathlib.Path, dict[str, Any]]]) -> str:
    ref = locales[0][1]
    ref_web = ref["web"]
    web_groups = list(ref_web.keys())
    str_keys, tpl_entries = collect_web_schema(ref_web)

    codes_union = " | ".join(ts_escape_str(d["_meta"]["code"]) for _, d in locales)

    lines = [
        "// Auto-generated by tools/gen_i18n.py from locales/*.json.",
        "// Do not edit by hand; edit locales/*.json and run `python tools/gen_i18n.py`.",
        "",
        f"export type LocaleCode = {codes_union};",
        "",
        "export interface LocaleMeta {",
        "  readonly code: LocaleCode;",
        "  readonly nativeName: string;",
        "  readonly shortLabel: string;",
        "  readonly showLunar: boolean;",
        "}",
        "",
        "export const SUPPORTED_LOCALES: readonly LocaleMeta[] = [",
    ]
    for _, d in locales:
        meta = d["_meta"]
        lines.append(
            f"  {{ code: {ts_escape_str(meta['code'])}, "
            f"nativeName: {ts_escape_str(meta['nativeName'])}, "
            f"shortLabel: {ts_escape_str(meta['shortLabel'])}, "
            f"showLunar: {'true' if meta['showLunar'] else 'false'} }},"
        )
    lines.append("] as const;")
    lines.append("")
    lines.append(
        "export const WEATHER_COND_KEYS = ["
        + ", ".join(ts_escape_str(k) for k in WEATHER_COND_KEYS)
        + "] as const;"
    )
    lines.append("export type WeatherCondKey = (typeof WEATHER_COND_KEYS)[number];")
    lines.append(
        "export const WEATHER_DAY_KEYS = ["
        + ", ".join(ts_escape_str(k) for k in WEATHER_DAY_KEYS)
        + "] as const;"
    )
    lines.append("export type WeatherDayKey = (typeof WEATHER_DAY_KEYS)[number];")
    lines.append("")
    lines.append("export interface Messages {")
    if "weather" not in web_groups:
        lines.append("  readonly weather: {")
        lines.append("    readonly cond: Record<WeatherCondKey, string>;")
        lines.append("    readonly day: Record<WeatherDayKey, string>;")
        lines.append("  };")
    for group in web_groups:
        lines.append(f"  readonly {group}: {{")
        if group == "weather":
            lines.append("    readonly cond: Record<WeatherCondKey, string>;")
            lines.append("    readonly day: Record<WeatherDayKey, string>;")
        for key, val in ref_web[group].items():
            if isinstance(val, str):
                lines.append(f"    readonly {key}: string;")
            else:
                typed_args = ", ".join(val["params"])
                lines.append(f"    readonly {key}: ({typed_args}) => string;")
        lines.append("  };")
    lines.append("}")
    lines.append("")
    lines.append("const _STR_PATHS: readonly (readonly [string, string])[] = [")
    for group, key in str_keys:
        lines.append(f"  [{ts_escape_str(group)}, {ts_escape_str(key)}],")
    lines.append("] as const;")
    lines.append("")
    lines.append("function _buildLocale(")
    lines.append("  condVals: readonly string[],")
    lines.append("  dayVals: readonly string[],")
    lines.append("  strVals: readonly string[],")
    lines.append("  templates: Record<string, Record<string, (...args: never[]) => string>>,")
    lines.append("): Messages {")
    lines.append("  const cond: Record<string, string> = {};")
    lines.append("  WEATHER_COND_KEYS.forEach((k, i) => { cond[k] = condVals[i]; });")
    lines.append("  const day: Record<string, string> = {};")
    lines.append("  WEATHER_DAY_KEYS.forEach((k, i) => { day[k] = dayVals[i]; });")
    lines.append("  const out: Record<string, Record<string, unknown>> = { weather: { cond, day } };")
    lines.append("  _STR_PATHS.forEach(([g, k], i) => {")
    lines.append("    (out[g] ??= {})[k] = strVals[i];")
    lines.append("  });")
    lines.append("  for (const [g, fns] of Object.entries(templates)) {")
    lines.append("    Object.assign((out[g] ??= {}), fns);")
    lines.append("  }")
    lines.append("  return out as unknown as Messages;")
    lines.append("}")
    lines.append("")
    lines.append("export const I18N: Record<LocaleCode, Messages> = {")

    tpl_by_group: dict[str, list[str]] = {}
    for group, key, _ in tpl_entries:
        tpl_by_group.setdefault(group, []).append(key)

    for _, d in locales:
        code = d["_meta"]["code"]
        lines.append(f"  {ts_escape_str(code)}: _buildLocale(")
        lines.append(
            "    [" + ", ".join(ts_escape_str(d["shared"]["weather"]["cond"][ck]) for ck in WEATHER_COND_KEYS) + "],"
        )
        lines.append(
            "    [" + ", ".join(ts_escape_str(d["shared"]["weather"]["day"][dk]) for dk in WEATHER_DAY_KEYS) + "],"
        )
        lines.append("    [")
        for group, key in str_keys:
            lines.append(f"      {ts_escape_str(d['web'][group][key])},")
        lines.append("    ],")
        lines.append("    {")
        for group, keys in tpl_by_group.items():
            lines.append(f"      {group}: {{")
            for k in keys:
                entry = d["web"][group][k]
                param_names = [p.split(":")[0] for p in entry["params"]]
                param_types = {p.split(":")[0]: p.split(":")[1] for p in entry["params"]}
                typed_args = ", ".join(entry["params"])
                if "template" in entry:
                    body = ts_template_literal(entry["template"], param_types)
                    lines.append(f"        {k}: ({typed_args}) => {body},")
                else:
                    count_var = param_names[0]
                    one_body = ts_template_literal(entry["one"], param_types)
                    other_body = ts_template_literal(entry["other"], param_types)
                    if one_body == other_body:
                        lines.append(f"        {k}: ({typed_args}) => {other_body},")
                    else:
                        lines.append(
                            f"        {k}: ({typed_args}) => ({count_var} === 1 ? {one_body} : {other_body}),"
                        )
            lines.append("      },")
        lines.append("    } as Record<string, Record<string, (...args: never[]) => string>>,")
        lines.append("  ),")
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
    parser = argparse.ArgumentParser(description="Generate and validate InkSlip v2 localization files.")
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
    fw_count = len(flatten_fw_strings(ref["firmware"]["strings"]))
    web_strs, web_tpls = collect_web_schema(ref["web"])
    print(
        f"[I18N] Validated {len(locales)} locales ({locale_list}): "
        f"{fw_count} firmware strings, "
        f"{len(web_strs) + len(web_tpls)} web entries."
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
