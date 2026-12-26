#!/usr/bin/env python3
"""Generate C++ and TypeScript bindings from single-source schema/*.json.

Usage:
    python tools/gen_schema.py          # Generate/update firmware & web files
    python tools/gen_schema.py --check  # Validate schema and verify files match
"""

from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys
from typing import Any

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
CONFIG_SCHEMA_PATH = REPO_ROOT / "schema" / "config.json"
API_SCHEMA_PATH = REPO_ROOT / "schema" / "api.json"

FW_CONFIG_H = REPO_ROOT / "firmware" / "lib" / "services" / "config_generated.h"
FW_CONFIG_CPP = REPO_ROOT / "firmware" / "lib" / "services" / "config_generated.cpp"
FW_API_H = REPO_ROOT / "firmware" / "lib" / "services" / "api_contract_generated.h"
WEB_SCHEMA_TS = REPO_ROOT / "web" / "src" / "generated" / "schema.ts"

VALID_TYPES = ("text", "choice", "bool", "u8", "u16", "i16", "u32")
VALID_ACCESS = ("public", "write_only", "internal")
VALID_GROUPS = ("reading", "display", "time", "power", "hardware", "network", "system", "internal")
VALID_METHODS = ("GET", "POST", "PUT", "PATCH", "DELETE")
VALID_AUTH = ("none", "token")

INT_BOUNDS = {
    "u8": (0, 255),
    "u16": (0, 65535),
    "i16": (-32768, 32767),
    "u32": (0, 4294967295),
}

CPP_TYPE_MAP = {
    "bool": "bool",
    "u8": "uint8_t",
    "u16": "uint16_t",
    "i16": "int16_t",
    "u32": "uint32_t",
}

CPP_FIELD_TYPE_ENUM = {
    "text": "ConfigType::kText",
    "choice": "ConfigType::kChoice",
    "bool": "ConfigType::kBool",
    "u8": "ConfigType::kU8",
    "u16": "ConfigType::kU16",
    "i16": "ConfigType::kI16",
    "u32": "ConfigType::kU32",
}

CPP_ACCESS_ENUM = {
    "public": "ConfigAccess::kPublic",
    "write_only": "ConfigAccess::kWriteOnly",
    "internal": "ConfigAccess::kInternal",
}

IDENT_RE = re.compile(r"^[a-zA-Z_][a-zA-Z0-9_]*$")


def cpp_escape(s: str) -> str:
    return (
        '"'
        + s.replace("\\", "\\\\")
        .replace('"', '\\"')
        .replace("\n", "\\n")
        .replace("\r", "\\r")
        .replace("\t", "\\t")
        + '"'
    )


def ts_escape(s: str) -> str:
    return json.dumps(s, ensure_ascii=False)


def to_pascal_case(name: str) -> str:
    parts = re.split(r"[^a-zA-Z0-9]+", name)
    return "".join(p[:1].upper() + p[1:] for p in parts if p)


def validate_config_schema(data: dict[str, Any]) -> list[str]:
    errors: list[str] = []
    if not isinstance(data.get("schemaVersion"), int) or data["schemaVersion"] < 1:
        errors.append("config.json: schemaVersion must be a positive integer")

    font_sizes = data.get("readerFontSizes")
    if (
        not isinstance(font_sizes, list)
        or not font_sizes
        or not all(isinstance(v, int) and 8 <= v <= 64 for v in font_sizes)
    ):
        errors.append("config.json: readerFontSizes must be a non-empty list of ints in [8, 64]")

    fields = data.get("fields")
    if not isinstance(fields, list) or not fields:
        errors.append("config.json: fields must be a non-empty list")
        return errors

    seen_ids: set[str] = set()
    seen_enums: set[str] = set()
    seen_legacy_ids: set[str] = set()
    all_field_ids = {f.get("id") for f in fields if isinstance(f.get("id"), str)}
    for idx, f in enumerate(fields):
        fid = f.get("id")
        if not isinstance(fid, str) or not IDENT_RE.match(fid) or len(fid) >= 24:
            errors.append(f"config.json: fields[{idx}].id must be an identifier < 24 chars")
            continue
        if fid in seen_ids:
            errors.append(f"config.json: duplicate field id '{fid}'")
        seen_ids.add(fid)

        ftype = f.get("type")
        if ftype not in VALID_TYPES:
            errors.append(f"config.json: '{fid}' has invalid type '{ftype}'")
            continue

        access = f.get("access")
        if access not in VALID_ACCESS:
            errors.append(f"config.json: '{fid}' has invalid access '{access}'")

        group = f.get("group")
        if not isinstance(group, str) or group not in VALID_GROUPS:
            errors.append(f"config.json: '{fid}' has invalid group '{group}'")
        if access == "internal" and group != "internal":
            errors.append(f"config.json: internal field '{fid}' must use group 'internal'")
        if access != "internal" and group == "internal":
            errors.append(f"config.json: public/write_only field '{fid}' cannot use group 'internal'")

        legacy_id = f.get("legacyId")
        if legacy_id is not None:
            if not isinstance(legacy_id, str) or not IDENT_RE.match(legacy_id) or len(legacy_id) >= 24:
                errors.append(f"config.json: '{fid}' legacyId must be an identifier < 24 chars")
            elif legacy_id in seen_legacy_ids or legacy_id in all_field_ids:
                errors.append(f"config.json: '{fid}' legacyId '{legacy_id}' collides with another field")
            else:
                seen_legacy_ids.add(legacy_id)

        if ftype == "bool" and not fid.endswith("Enabled"):
            errors.append(f"config.json: bool field '{fid}' must end with 'Enabled'")

        if ftype == "text":
            cap = f.get("capacity")
            default = f.get("default")
            if not isinstance(cap, int) or cap < 2 or cap > 256:
                errors.append(f"config.json: text field '{fid}' capacity must be in [2, 256]")
            elif not isinstance(default, str) or len(default.encode("utf-8")) >= cap:
                errors.append(f"config.json: text field '{fid}' default must fit within capacity")
        elif ftype == "bool":
            if not isinstance(f.get("default"), bool):
                errors.append(f"config.json: bool field '{fid}' default must be bool")
        elif ftype == "choice":
            enum_name = f.get("enumName")
            if not isinstance(enum_name, str) or not IDENT_RE.match(enum_name):
                errors.append(f"config.json: choice field '{fid}' missing valid enumName")
            elif enum_name in seen_enums:
                errors.append(f"config.json: duplicate enumName '{enum_name}'")
            else:
                seen_enums.add(enum_name)

            choices = f.get("choices")
            if not isinstance(choices, list) or not choices or len(choices) > 32:
                errors.append(f"config.json: choice field '{fid}' must have 1..32 choices")
                continue
            choice_names: set[str] = set()
            choice_vals: set[int] = set()
            for c in choices:
                cname = c.get("name")
                cpp_name = c.get("cppName")
                cval = c.get("value")
                if not isinstance(cname, str) or not cname or len(cname) >= 16:
                    errors.append(f"config.json: choice in '{fid}' name must be 1..15 chars")
                elif "/" in cname or " " in cname:
                    errors.append(f"config.json: choice name '{cname}' in '{fid}' must not contain spaces or slashes")
                if not isinstance(cpp_name, str) or not IDENT_RE.match(cpp_name):
                    errors.append(f"config.json: choice in '{fid}' missing valid cppName")
                if not isinstance(cval, int) or not (0 <= cval <= 255):
                    errors.append(f"config.json: choice in '{fid}' value must be u8")
                if cname in choice_names:
                    errors.append(f"config.json: duplicate choice name '{cname}' in '{fid}'")
                if cval in choice_vals:
                    errors.append(f"config.json: duplicate choice value {cval} in '{fid}'")
                choice_names.add(str(cname))
                if isinstance(cval, int):
                    choice_vals.add(cval)
                aliases = c.get("aliases", [])
                if not isinstance(aliases, list):
                    errors.append(f"config.json: choice '{cname}' in '{fid}' aliases must be a list")
                else:
                    for alias in aliases:
                        if not isinstance(alias, str) or not alias or len(alias) >= 16:
                            errors.append(f"config.json: alias in '{fid}' must be 1..15 chars")
                        elif alias in choice_names:
                            errors.append(f"config.json: duplicate/alias choice name '{alias}' in '{fid}'")
                        else:
                            choice_names.add(alias)
            if f.get("default") not in choice_names:
                errors.append(f"config.json: choice field '{fid}' default must match a choice name")
        else:
            lo, hi = INT_BOUNDS[ftype]
            fmin = f.get("min")
            fmax = f.get("max")
            fdef = f.get("default")
            if not isinstance(fmin, int) or not isinstance(fmax, int) or not isinstance(fdef, int):
                errors.append(f"config.json: integer field '{fid}' requires int min, max, default")
            elif fmin < lo or fmax > hi or fmin > fmax or not (fmin <= fdef <= fmax):
                errors.append(
                    f"config.json: integer field '{fid}' bounds [{fmin}, {fmax}] / default {fdef} out of {ftype} range"
                )
            allowed = f.get("allowedValues")
            if allowed is not None:
                if (
                    not isinstance(allowed, list)
                    or not allowed
                    or not all(isinstance(v, int) and fmin <= v <= fmax for v in allowed)
                    or fdef not in allowed
                ):
                    errors.append(f"config.json: '{fid}' allowedValues invalid or omits default")
    return errors


MODEL_TYPES = ("string", "u32", "u64", "i32", "bool")
MODEL_ARRAY_TYPES = ("u32",)
TS_MODEL_TYPES = {"string": "string", "u32": "number", "u64": "number", "i32": "number", "bool": "boolean"}
REQUIRED_MODELS = ("errorBody", "authRequest", "authResponse", "systemInfo")


def validate_api_errors_and_models(data: dict[str, Any]) -> list[str]:
    errors: list[str] = []
    errs = data.get("errors")
    if not isinstance(errs, list) or not errs:
        errors.append("api.json: errors must be a non-empty list")
    else:
        seen_ids: set[str] = set()
        seen_codes: set[str] = set()
        for idx, e in enumerate(errs):
            eid = e.get("id")
            status = e.get("status")
            code = e.get("code")
            if not isinstance(eid, str) or not IDENT_RE.match(eid) or eid in seen_ids:
                errors.append(f"api.json: errors[{idx}].id must be a unique identifier")
            else:
                seen_ids.add(eid)
            if not isinstance(status, int) or not (400 <= status <= 599):
                errors.append(f"api.json: errors[{idx}].status must be an HTTP 4xx/5xx int")
            if not isinstance(code, str) or not re.match(r"^[a-z][a-z0-9_]*$", code) or code in seen_codes:
                errors.append(f"api.json: errors[{idx}].code must be a unique snake_case string")
            else:
                seen_codes.add(code)

    models = data.get("models")
    if not isinstance(models, dict):
        errors.append("api.json: missing models object")
        return errors
    for name in REQUIRED_MODELS:
        if name not in models:
            errors.append(f"api.json: models.{name} is required")
    for name, fields in models.items():
        if not IDENT_RE.match(name) or not isinstance(fields, list) or not fields:
            errors.append(f"api.json: models.{name} must be a non-empty field list")
            continue
        keys: set[str] = set()
        for f in fields:
            key = f.get("key")
            if not isinstance(key, str) or not IDENT_RE.match(key) or key in keys:
                errors.append(f"api.json: models.{name} has invalid or duplicate key '{key}'")
            else:
                keys.add(key)
            ftype = f.get("type")
            is_valid_type = (
                ftype in MODEL_TYPES
                or (isinstance(ftype, str) and ftype.endswith("[]") and
                    (ftype[:-2] in models or ftype[:-2] in MODEL_ARRAY_TYPES))
            )
            if not is_valid_type:
                errors.append(f"api.json: models.{name}.{key} has invalid type '{ftype}'")
            enum_values = f.get("enum")
            if enum_values is not None:
                if (
                    not isinstance(enum_values, list)
                    or not enum_values
                    or not all(isinstance(v, str) and v for v in enum_values)
                    or len(set(enum_values)) != len(enum_values)
                ):
                    errors.append(f"api.json: models.{name}.{key} enum must contain unique non-empty strings")
            if "optional" in f and not isinstance(f["optional"], bool):
                errors.append(f"api.json: models.{name}.{key} optional must be bool")
    return errors


def validate_api_schema(data: dict[str, Any]) -> list[str]:
    errors: list[str] = []
    if not isinstance(data.get("apiVersion"), int) or data["apiVersion"] < 1:
        errors.append("api.json: apiVersion must be a positive integer")

    headers = data.get("headers")
    if not isinstance(headers, dict):
        errors.append("api.json: missing headers object")
    else:
        for req in ("csrf", "csrfValue", "authToken", "cacheControl"):
            if not isinstance(headers.get(req), str) or not headers[req]:
                errors.append(f"api.json: headers.{req} must be a non-empty string")

    vfs = data.get("vfsPolicy")
    if not isinstance(vfs, dict):
        errors.append("api.json: missing vfsPolicy object")
    else:
        user_roots = vfs.get("userRoots")
        prot_roots = vfs.get("protectedRoots")
        if not isinstance(user_roots, list) or not user_roots:
            errors.append("api.json: vfsPolicy.userRoots must be non-empty")
        if not isinstance(prot_roots, list) or not prot_roots:
            errors.append("api.json: vfsPolicy.protectedRoots must be non-empty")
        if isinstance(user_roots, list) and isinstance(prot_roots, list):
            for u in user_roots:
                for p in prot_roots:
                    if u == p or u.startswith(p + "/") or p.startswith(u + "/"):
                        errors.append(f"api.json: VFS root overlap between user '{u}' and protected '{p}'")

    errors.extend(validate_api_errors_and_models(data))

    endpoints = data.get("endpoints")
    if not isinstance(endpoints, list) or not endpoints:
        errors.append("api.json: endpoints must be a non-empty list")
        return errors

    seen_ids: set[str] = set()
    seen_routes: set[tuple[str, str]] = set()
    for idx, ep in enumerate(endpoints):
        eid = ep.get("id")
        method = ep.get("method")
        path = ep.get("path")
        auth = ep.get("auth")
        csrf = ep.get("requiresCsrfHeader")
        if not isinstance(eid, str) or not IDENT_RE.match(eid):
            errors.append(f"api.json: endpoints[{idx}].id must be a valid identifier")
        elif eid in seen_ids:
            errors.append(f"api.json: duplicate endpoint id '{eid}'")
        else:
            seen_ids.add(eid)

        if method not in VALID_METHODS:
            errors.append(f"api.json: endpoint '{eid}' has invalid method '{method}'")
        if not isinstance(path, str) or not path.startswith("/api/"):
            errors.append(f"api.json: endpoint '{eid}' path must start with '/api/'")
        if auth not in VALID_AUTH:
            errors.append(f"api.json: endpoint '{eid}' has invalid auth '{auth}'")
        if not isinstance(csrf, bool):
            errors.append(f"api.json: endpoint '{eid}' requiresCsrfHeader must be bool")
        elif method != "GET" and not csrf:
            errors.append(f"api.json: non-GET endpoint '{eid}' ({method} {path}) must set requiresCsrfHeader=true")

        route = (str(method), str(path))
        if route in seen_routes:
            errors.append(f"api.json: duplicate route {method} {path}")
        seen_routes.add(route)
    return errors


def generate_fw_config_h(cfg: dict[str, Any]) -> str:
    fields = cfg["fields"]
    font_sizes = cfg["readerFontSizes"]
    lines: list[str] = [
        "// Generated by tools/gen_schema.py from schema/config.json. Do not edit.",
        "#pragma once",
        "",
        "#include <cerrno>",
        "#include <climits>",
        "#include <cstddef>",
        "#include <cstdint>",
        "#include <type_traits>",
        "",
        "namespace services {",
        "",
        f"inline constexpr uint16_t kConfigSchemaVersion = {cfg['schemaVersion']}u;",
        f"inline constexpr uint8_t kReaderFontSizes[] = {{{', '.join(f'{v}u' for v in font_sizes)}}};",
        f"inline constexpr size_t kReaderFontSizeCount = {len(font_sizes)}u;",
        "",
    ]

    # Emit strongly-typed choice enums
    for f in fields:
        if f["type"] != "choice":
            continue
        lines.append(f"enum class {f['enumName']} : uint8_t {{")
        for c in f["choices"]:
            lines.append(f"    {c['cppName']} = {c['value']}u,")
        lines.append("};")
        lines.append("")

    # Emit zero-initializable Config struct (guaranteed .bss placement when static)
    lines.append("// Zero-initializable runtime configuration struct.")
    lines.append("// Keep all members zero-initialized so static instances reside in .bss (ADR-0011).")
    lines.append("// Call configInitDefaults(cfg) to populate schema default values without stack copies.")
    lines.append("struct Config {")
    for f in fields:
        fid = f["id"]
        ftype = f["type"]
        if ftype == "text":
            lines.append(f"    char {fid}[{f['capacity']}];")
        elif ftype == "choice":
            lines.append(f"    uint8_t {fid};  // {f['enumName']}")
        else:
            lines.append(f"    {CPP_TYPE_MAP[ftype]} {fid};")
    lines.append("};")
    lines.append("")
    lines.append("static_assert(std::is_trivially_copyable<Config>::value, \"Config must be trivially copyable\");")
    lines.append("static_assert(std::is_standard_layout<Config>::value, \"Config must be standard layout\");")
    lines.append("")

    lines.extend([
        "enum class ConfigAccess : uint8_t { kPublic, kWriteOnly, kInternal };",
        "enum class ConfigType : uint8_t { kText, kChoice, kBool, kU8, kU16, kI16, kU32 };",
        "",
        "struct ConfigChoice {",
        "    char name[16];",
        "    uint8_t value;",
        "};",
        "",
        "struct ConfigFieldMeta {",
        "    char id[24];",
        "    ConfigAccess access;",
        "    ConfigType type;",
        "    uint8_t preserveOnReset;",
        "    uint16_t offset;",
        "    int32_t minValue;",
        "    uint32_t maxValue;  // text capacity, integer upper bound, or choice count",
        "    const ConfigChoice* choices;",
        "    const uint16_t* allowedValues;",
        "    uint8_t allowedCount;",
        "",
        "    bool isString() const { return type == ConfigType::kText || type == ConfigType::kChoice; }",
        "};",
        "",
        f"inline constexpr size_t kConfigFieldCount = {len(fields)}u;",
        "",
        "size_t configFieldCount();",
        "ConfigFieldMeta configFieldAt(size_t index);",
        "size_t findConfigField(const char* id);",
        "size_t findLegacyConfigField(const char* id);",
        "void configInitDefaults(Config& cfg, bool preserveUserState = false);",
        "bool configFormatField(const Config& cfg, size_t index, char* out, size_t capacity);",
        "bool configParseField(Config& cfg, size_t index, const char* value);",
        "",
        "}  // namespace services",
        "",
    ])
    return "\n".join(lines)


def generate_fw_config_cpp(cfg: dict[str, Any]) -> str:
    fields = cfg["fields"]
    lines: list[str] = [
        "// Generated by tools/gen_schema.py from schema/config.json. Do not edit.",
        '#include "config_generated.h"',
        '#include "progmem.h"',
        "",
        "#include <cerrno>",
        "#include <climits>",
        "#include <cstddef>",
        "#include <cstdio>",
        "#include <cstdlib>",
        "#include <cstring>",
        "",
        "namespace services {",
        "namespace {",
        "",
    ]

    # Choice tables in PROGMEM (aliases keep legacy config values parseable)
    for f in fields:
        if f["type"] == "choice":
            tbl = f"kChoices_{f['id']}"
            lines.append(f"static const ConfigChoice {tbl}[] INKSLIP_PROGMEM = {{")
            for c in f["choices"]:
                lines.append(f"    {{{cpp_escape(c['name'])}, {c['value']}u}},")
                for alias in c.get("aliases", []):
                    lines.append(f"    {{{cpp_escape(alias)}, {c['value']}u}},")
            lines.append("};")
            lines.append("")

    # Allowed-value tables in PROGMEM
    for f in fields:
        if f.get("allowedValues"):
            tbl = f"kAllowed_{f['id']}"
            vals = ", ".join(f"{v}u" for v in f["allowedValues"])
            lines.append(f"static const uint16_t {tbl}[] INKSLIP_PROGMEM = {{{vals}}};")
            lines.append("")

    # Field metadata table in PROGMEM
    lines.append("static const ConfigFieldMeta kFieldMeta[] INKSLIP_PROGMEM = {")
    for f in fields:
        fid = f["id"]
        ftype = f["type"]
        access = CPP_ACCESS_ENUM[f["access"]]
        ctype = CPP_FIELD_TYPE_ENUM[ftype]
        preserve = 1 if f.get("preserveOnReset") else 0
        offset_expr = f"static_cast<uint16_t>(offsetof(Config, {fid}))"
        choices_ptr = f"kChoices_{fid}" if ftype == "choice" else "nullptr"
        allowed_ptr = f"kAllowed_{fid}" if f.get("allowedValues") else "nullptr"
        allowed_cnt = len(f["allowedValues"]) if f.get("allowedValues") else 0

        if ftype == "text":
            min_v = "0"
            max_v = f"{f['capacity']}u"
        elif ftype == "choice":
            min_v = "0"
            entry_count = sum(1 + len(c.get("aliases", [])) for c in f["choices"])
            max_v = f"{entry_count}u"
        elif ftype == "bool":
            min_v = "0"
            max_v = "1u"
        else:
            min_v = str(f["min"])
            max_v = f"{f['max']}u"

        lines.append(
            f"    {{{cpp_escape(fid)}, {access}, {ctype}, {preserve}u, {offset_expr}, "
            f"{min_v}, {max_v}, {choices_ptr}, {allowed_ptr}, {allowed_cnt}u}},"
        )
    lines.append("};")
    lines.append("")
    lines.append("static_assert(sizeof(kFieldMeta) / sizeof(kFieldMeta[0]) == kConfigFieldCount,")
    lines.append('              "Field metadata count mismatch");')
    lines.append("")

    legacy_fields = [
        (idx, f) for idx, f in enumerate(fields) if f.get("legacyId")
    ]
    if legacy_fields:
        lines.append("struct ConfigLegacyField {")
        lines.append("    char id[24];")
        lines.append("    uint8_t fieldIndex;")
        lines.append("};")
        lines.append("")
        lines.append("static const ConfigLegacyField kLegacyFieldMeta[] INKSLIP_PROGMEM = {")
        for idx, f in legacy_fields:
            lines.append(f"    {{{cpp_escape(f['legacyId'])}, {idx}u}},")
        lines.append("};")
        lines.append(f"static constexpr size_t kLegacyFieldCount = {len(legacy_fields)}u;")
        lines.append("")

    lines.extend([
        "bool parseSignedInt(const char* value, int32_t& out) {",
        "    if (!value || !value[0]) return false;",
        "    errno = 0;",
        "    char* end = nullptr;",
        "    const long parsed = std::strtol(value, &end, 10);",
        "    if (errno == ERANGE || !end || end == value || *end != '\\0') return false;",
        "    if (parsed < INT32_MIN || parsed > INT32_MAX) return false;",
        "    out = static_cast<int32_t>(parsed);",
        "    return true;",
        "}",
        "",
        "bool parseUnsignedInt(const char* value, uint32_t& out) {",
        "    if (!value || !value[0] || value[0] == '-' || value[0] == '+') return false;",
        "    errno = 0;",
        "    char* end = nullptr;",
        "    const unsigned long parsed = std::strtoul(value, &end, 10);",
        "    if (errno == ERANGE || !end || end == value || *end != '\\0') return false;",
        "    if (parsed > UINT32_MAX) return false;",
        "    out = static_cast<uint32_t>(parsed);",
        "    return true;",
        "}",
        "",
        "bool checkAllowed(const ConfigFieldMeta& meta, uint32_t v) {",
        "    if (!meta.allowedValues || meta.allowedCount == 0u) return true;",
        "    for (uint8_t i = 0; i < meta.allowedCount; ++i) {",
        "        if (INKSLIP_PGM_READ_U16(&meta.allowedValues[i]) == v) return true;",
        "    }",
        "    return false;",
        "}",
        "",
        "}  // namespace",
        "",
        "size_t configFieldCount() { return kConfigFieldCount; }",
        "",
        "ConfigFieldMeta configFieldAt(size_t index) {",
        "    ConfigFieldMeta meta{};",
        "    if (index < kConfigFieldCount) {",
        "        INKSLIP_PGM_MEMCPY(&meta, &kFieldMeta[index], sizeof(meta));",
        "    }",
        "    return meta;",
        "}",
        "",
        "size_t findConfigField(const char* id) {",
        "    if (!id || !id[0]) return kConfigFieldCount;",
        "    for (size_t i = 0; i < kConfigFieldCount; ++i) {",
        "        if (INKSLIP_PGM_STRCMP(id, kFieldMeta[i].id) == 0) return i;",
        "    }",
        "    return kConfigFieldCount;",
        "}",
        "",
        "size_t findLegacyConfigField(const char* id) {",
        "    if (!id || !id[0]) return kConfigFieldCount;",
    ])
    if legacy_fields:
        lines.extend([
            "    for (size_t i = 0; i < kLegacyFieldCount; ++i) {",
            "        ConfigLegacyField legacy{};",
            "        INKSLIP_PGM_MEMCPY(&legacy, &kLegacyFieldMeta[i], sizeof(legacy));",
            "        if (std::strcmp(id, legacy.id) == 0) return legacy.fieldIndex;",
            "    }",
        ])
    lines.extend([
        "    return kConfigFieldCount;",
        "}",
        "",
        "void configInitDefaults(Config& cfg, bool preserveUserState) {",
    ])

    # Emit default initialization per field without allocating a Config on stack
    for f in fields:
        fid = f["id"]
        ftype = f["type"]
        preserve = bool(f.get("preserveOnReset"))
        indent = "        " if preserve else "    "
        if preserve:
            lines.append("    if (!preserveUserState) {")
        if ftype == "text":
            default_str = f["default"]
            if default_str == "":
                lines.append(f"{indent}std::memset(cfg.{fid}, 0, sizeof(cfg.{fid}));")
            else:
                lines.append(f"{indent}std::memset(cfg.{fid}, 0, sizeof(cfg.{fid}));")
                lines.append(f"{indent}std::snprintf(cfg.{fid}, sizeof(cfg.{fid}), \"%s\", {cpp_escape(default_str)});")
        elif ftype == "choice":
            cval = next(c["value"] for c in f["choices"] if c["name"] == f["default"])
            lines.append(f"{indent}cfg.{fid} = {cval}u;")
        elif ftype == "bool":
            lines.append(f"{indent}cfg.{fid} = {'true' if f['default'] else 'false'};")
        elif ftype == "i16":
            lines.append(f"{indent}cfg.{fid} = {f['default']};")
        else:
            lines.append(f"{indent}cfg.{fid} = {f['default']}u;")
        if preserve:
            lines.append("    }")

    lines.extend([
        "}",
        "",
        "bool configFormatField(const Config& cfg, size_t index, char* out, size_t capacity) {",
        "    if (!out || capacity == 0u || index >= kConfigFieldCount) return false;",
        "    const ConfigFieldMeta meta = configFieldAt(index);",
        "    const auto* base = reinterpret_cast<const uint8_t*>(&cfg) + meta.offset;",
        "    switch (meta.type) {",
        "        case ConfigType::kText:",
        '            std::snprintf(out, capacity, "%s", reinterpret_cast<const char*>(base));',
        "            return true;",
        "        case ConfigType::kChoice: {",
        "            const uint8_t val = *base;",
        "            for (uint32_t i = 0; i < meta.maxValue; ++i) {",
        "                ConfigChoice ch{};",
        "                INKSLIP_PGM_MEMCPY(&ch, &meta.choices[i], sizeof(ch));",
        "                if (ch.value == val) {",
        '                    std::snprintf(out, capacity, "%s", ch.name);',
        "                    return true;",
        "                }",
        "            }",
        "            return false;",
        "        }",
        "        case ConfigType::kBool: {",
        "            bool v = false;",
        "            std::memcpy(&v, base, sizeof(v));",
        '            std::snprintf(out, capacity, "%s", v ? "true" : "false");',
        "            return true;",
        "        }",
        "        case ConfigType::kU8:",
        '            std::snprintf(out, capacity, "%u", static_cast<unsigned>(*base));',
        "            return true;",
        "        case ConfigType::kU16: {",
        "            uint16_t v = 0;",
        "            std::memcpy(&v, base, sizeof(v));",
        '            std::snprintf(out, capacity, "%u", static_cast<unsigned>(v));',
        "            return true;",
        "        }",
        "        case ConfigType::kI16: {",
        "            int16_t v = 0;",
        "            std::memcpy(&v, base, sizeof(v));",
        '            std::snprintf(out, capacity, "%d", static_cast<int>(v));',
        "            return true;",
        "        }",
        "        case ConfigType::kU32: {",
        "            uint32_t v = 0;",
        "            std::memcpy(&v, base, sizeof(v));",
        '            std::snprintf(out, capacity, "%lu", static_cast<unsigned long>(v));',
        "            return true;",
        "        }",
        "    }",
        "    return false;",
        "}",
        "",
        "bool configParseField(Config& cfg, size_t index, const char* value) {",
        "    if (!value || index >= kConfigFieldCount) return false;",
        "    const ConfigFieldMeta meta = configFieldAt(index);",
        "    auto* base = reinterpret_cast<uint8_t*>(&cfg) + meta.offset;",
        "    switch (meta.type) {",
        "        case ConfigType::kText: {",
        "            const size_t len = std::strlen(value);",
        "            if (len >= meta.maxValue) return false;",
        "            for (size_t i = 0; i < len; ++i) {",
        "                if (value[i] == '\\r' || value[i] == '\\n') return false;",
        "            }",
        "            std::memset(base, 0, meta.maxValue);",
        "            if (len > 0u) std::memcpy(base, value, len);",
        "            return true;",
        "        }",
        "        case ConfigType::kChoice: {",
        "            for (uint32_t i = 0; i < meta.maxValue; ++i) {",
        "                ConfigChoice ch{};",
        "                INKSLIP_PGM_MEMCPY(&ch, &meta.choices[i], sizeof(ch));",
        "                if (std::strcmp(value, ch.name) == 0) {",
        "                    *base = ch.value;",
        "                    return true;",
        "                }",
        "            }",
        "            return false;",
        "        }",
        "        case ConfigType::kBool: {",
        "            bool v = false;",
        '            if (std::strcmp(value, "true") == 0 || std::strcmp(value, "1") == 0) {',
        "                v = true;",
        '            } else if (std::strcmp(value, "false") == 0 || std::strcmp(value, "0") == 0) {',
        "                v = false;",
        "            } else {",
        "                return false;",
        "            }",
        "            std::memcpy(base, &v, sizeof(v));",
        "            return true;",
        "        }",
        "        case ConfigType::kU8: {",
        "            uint32_t parsed = 0;",
        "            if (!parseUnsignedInt(value, parsed)) return false;",
        "            if (static_cast<int32_t>(parsed) < meta.minValue || parsed > meta.maxValue) return false;",
        "            if (!checkAllowed(meta, parsed)) return false;",
        "            *base = static_cast<uint8_t>(parsed);",
        "            return true;",
        "        }",
        "        case ConfigType::kU16: {",
        "            uint32_t parsed = 0;",
        "            if (!parseUnsignedInt(value, parsed)) return false;",
        "            if (static_cast<int32_t>(parsed) < meta.minValue || parsed > meta.maxValue) return false;",
        "            if (!checkAllowed(meta, parsed)) return false;",
        "            const uint16_t v = static_cast<uint16_t>(parsed);",
        "            std::memcpy(base, &v, sizeof(v));",
        "            return true;",
        "        }",
        "        case ConfigType::kI16: {",
        "            int32_t parsed = 0;",
        "            if (!parseSignedInt(value, parsed)) return false;",
        "            if (parsed < meta.minValue || parsed > static_cast<int32_t>(meta.maxValue)) return false;",
        "            const int16_t v = static_cast<int16_t>(parsed);",
        "            std::memcpy(base, &v, sizeof(v));",
        "            return true;",
        "        }",
        "        case ConfigType::kU32: {",
        "            uint32_t parsed = 0;",
        "            if (!parseUnsignedInt(value, parsed)) return false;",
        "            if (parsed < static_cast<uint32_t>(meta.minValue) || parsed > meta.maxValue) return false;",
        "            std::memcpy(base, &parsed, sizeof(parsed));",
        "            return true;",
        "        }",
        "    }",
        "    return false;",
        "}",
        "",
        "}  // namespace services",
        "",
    ])
    return "\n".join(lines)


def generate_fw_api_h(api: dict[str, Any]) -> str:
    hdrs = api["headers"]
    vfs = api["vfsPolicy"]
    eps = api["endpoints"]
    lines: list[str] = [
        "// Generated by tools/gen_schema.py from schema/api.json. Do not edit.",
        "#pragma once",
        "",
        "#include <cerrno>",
        "#include <climits>",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "#include \"progmem.h\"",
        "",
        "namespace api {",
        "",
        f"inline constexpr uint8_t kApiVersion = {api['apiVersion']}u;",
        f"inline constexpr char kHeaderCsrf[] = {cpp_escape(hdrs['csrf'])};",
        f"inline constexpr char kHeaderCsrfValue[] = {cpp_escape(hdrs['csrfValue'])};",
        f"inline constexpr char kHeaderAuthToken[] = {cpp_escape(hdrs['authToken'])};",
        f"inline constexpr char kHeaderCacheControl[] = {cpp_escape(hdrs['cacheControl'])};",
        "",
        f"inline constexpr char kVfsConfigPath[] = {cpp_escape(vfs['configPath'])};",
        f"inline constexpr char kVfsSystemFontsDir[] = {cpp_escape(vfs['systemFontsDir'])};",
        f"inline constexpr char kVfsStateDir[] = {cpp_escape(vfs['stateDir'])};",
        f"inline constexpr char kVfsCacheDir[] = {cpp_escape(vfs['cacheDir'])};",
        f"inline constexpr char kVfsSdPartitionPrefix[] = {cpp_escape(vfs.get('sdPartitionPrefix', '/mnt/mmcblk0p'))};",
        "",
        f"inline constexpr const char* kUserVfsRoots[] = {{{', '.join(cpp_escape(r) for r in vfs['userRoots'])}}};",
        f"inline constexpr size_t kUserVfsRootCount = {len(vfs['userRoots'])}u;",
        f"inline constexpr const char* kProtectedVfsRoots[] = {{{', '.join(cpp_escape(r) for r in vfs['protectedRoots'])}}};",
        f"inline constexpr size_t kProtectedVfsRootCount = {len(vfs['protectedRoots'])}u;",
        "",
        "// REST API v2 endpoint paths (PROGMEM on ESP8266; copy out before use)",
    ]

    emitted_paths: set[str] = set()
    for ep in eps:
        const_name = f"kPath{to_pascal_case(ep['id'])}"
        lines.append(
            f"inline constexpr char {const_name}[] INKSLIP_PROGMEM = {cpp_escape(ep['path'])};  // {ep['method']}"
        )
        emitted_paths.add(const_name)

    lines.extend([
        f"inline constexpr size_t kApiEndpointCount = {len(eps)}u;",
        "",
        "// Error codes (JSON error field) and HTTP status; strings live in PROGMEM on ESP8266",
        "// and must be copied out (INKSLIP_PGM_STRNCPY) before use.",
    ])
    for e in api["errors"]:
        pas = to_pascal_case(e["id"])
        lines.append(f"inline constexpr char kErr{pas}[] INKSLIP_PROGMEM = {cpp_escape(e['code'])};")
        lines.append(f"inline constexpr uint16_t kErr{pas}Status = {e['status']}u;")
    lines.extend(["", "// JSON model keys (api::kModel<Model><Key>)"])
    for mname, mfields in api["models"].items():
        for f in mfields:
            lines.append(
                f"inline constexpr char kModel{to_pascal_case(mname)}{to_pascal_case(f['key'])}[] INKSLIP_PROGMEM = {cpp_escape(f['key'])};"
            )
    lines.extend([
        "",
        "}  // namespace api",
        "",
    ])
    return "\n".join(lines)


def generate_web_ts(cfg: dict[str, Any], api: dict[str, Any]) -> str:
    fields = cfg["fields"]
    lines: list[str] = [
        "// Generated by tools/gen_schema.py from schema/config.json and schema/api.json. Do not edit.",
        "",
        f"export const CONFIG_SCHEMA_VERSION = {cfg['schemaVersion']} as const;",
        f"export const API_VERSION = {api['apiVersion']} as const;",
        f"export const READER_FONT_SIZES = [{', '.join(str(v) for v in cfg['readerFontSizes'])}] as const;",
        "",
        "export type ConfigAccess = 'public' | 'write_only' | 'internal';",
        "export type ConfigFieldType = 'text' | 'choice' | 'bool' | 'u8' | 'u16' | 'i16' | 'u32';",
        "",
    ]

    # Choice literal unions
    choice_type_map: dict[str, str] = {}
    for f in fields:
        if f["type"] == "choice":
            tname = f["enumName"]
            choice_type_map[f["id"]] = tname
            union = " | ".join(ts_escape(c["name"]) for c in f["choices"])
            lines.append(f"export type {tname} = {union};")
    lines.append("")

    def ts_field_type(f: dict[str, Any]) -> str:
        t = f["type"]
        if t == "text":
            return "string"
        if t == "bool":
            return "boolean"
        if t == "choice":
            return choice_type_map[f["id"]]
        return "number"

    # PublicConfig (returned by GET /api/config)
    lines.append("export interface PublicConfig {")
    for f in fields:
        if f["access"] == "public":
            lines.append(f"  {f['id']}: {ts_field_type(f)};")
    lines.append("}")
    lines.append("")

    # ConfigPatch (accepted by PATCH /api/config: public + write_only)
    lines.append("export interface ConfigPatch {")
    for f in fields:
        if f["access"] in ("public", "write_only"):
            lines.append(f"  {f['id']}?: {ts_field_type(f)};")
    lines.append("}")
    lines.append("")

    # Defaults for public fields
    lines.append("export const PUBLIC_CONFIG_DEFAULTS: PublicConfig = {")
    for f in fields:
        if f["access"] == "public":
            lines.append(f"  {f['id']}: {json.dumps(f['default'], ensure_ascii=False)},")
    lines.append("};")
    lines.append("")

    # Field metadata specs for UI forms and client-side validation
    lines.append("export interface ConfigFieldSpec {")
    lines.append("  readonly id: string;")
    lines.append("  readonly type: ConfigFieldType;")
    lines.append("  readonly access: ConfigAccess;")
    lines.append("  readonly group: string;")
    lines.append("  readonly defaultValue: string | number | boolean;")
    lines.append("  readonly min?: number;")
    lines.append("  readonly max?: number;")
    lines.append("  readonly maxLength?: number;")
    lines.append("  readonly choices?: readonly string[];")
    lines.append("  readonly allowedValues?: readonly number[];")
    lines.append("  readonly preserveOnReset?: boolean;")
    lines.append("}")
    lines.append("")
    lines.append("export const CONFIG_FIELD_SPECS: readonly ConfigFieldSpec[] = [")
    for f in fields:
        parts = [
            f"id: {ts_escape(f['id'])}",
            f"type: {ts_escape(f['type'])}",
            f"access: {ts_escape(f['access'])}",
            f"group: {ts_escape(f['group'])}",
            f"defaultValue: {json.dumps(f['default'], ensure_ascii=False)}",
        ]
        if f["type"] == "text":
            parts.append(f"maxLength: {f['capacity'] - 1}")
        elif f["type"] == "choice":
            cnames = ", ".join(ts_escape(c["name"]) for c in f["choices"])
            parts.append(f"choices: [{cnames}]")
        elif f["type"] in INT_BOUNDS:
            parts.append(f"min: {f['min']}")
            parts.append(f"max: {f['max']}")
            if f.get("allowedValues"):
                av = ", ".join(str(v) for v in f["allowedValues"])
                parts.append(f"allowedValues: [{av}]")
        if f.get("preserveOnReset"):
            parts.append("preserveOnReset: true")
        lines.append("  { " + ", ".join(parts) + " },")
    lines.append("] as const;")
    lines.append("")

    # API contract constants
    hdrs = api["headers"]
    vfs = api["vfsPolicy"]
    lines.append("export const API_HEADERS = {")
    lines.append(f"  csrf: {ts_escape(hdrs['csrf'])},")
    lines.append(f"  csrfValue: {ts_escape(hdrs['csrfValue'])},")
    lines.append(f"  authToken: {ts_escape(hdrs['authToken'])},")
    lines.append(f"  cacheControl: {ts_escape(hdrs['cacheControl'])},")
    lines.append("} as const;")
    lines.append("")

    lines.append("export const VFS_POLICY = {")
    lines.append(f"  userRoots: [{', '.join(ts_escape(r) for r in vfs['userRoots'])}] as const,")
    lines.append(f"  sdPartitionPrefix: {ts_escape(vfs.get('sdPartitionPrefix', '/mnt/mmcblk0p'))},")
    lines.append(f"  protectedRoots: [{', '.join(ts_escape(r) for r in vfs['protectedRoots'])}] as const,")
    lines.append(f"  configPath: {ts_escape(vfs['configPath'])},")
    lines.append(f"  systemFontsDir: {ts_escape(vfs['systemFontsDir'])},")
    lines.append(f"  stateDir: {ts_escape(vfs['stateDir'])},")
    lines.append(f"  cacheDir: {ts_escape(vfs['cacheDir'])},")
    lines.append("} as const;")
    lines.append("")

    lines.append("export interface ApiEndpointSpec {")
    lines.append("  readonly id: string;")
    lines.append("  readonly method: 'GET' | 'POST' | 'PUT' | 'PATCH' | 'DELETE';")
    lines.append("  readonly path: string;")
    lines.append("  readonly auth: 'none' | 'token';")
    lines.append("  readonly requiresCsrfHeader: boolean;")
    lines.append("}")
    lines.append("")
    lines.append("export const API_ENDPOINTS = {")
    for ep in api["endpoints"]:
        lines.append(
            f"  {ep['id']}: {{ id: {ts_escape(ep['id'])}, method: {ts_escape(ep['method'])}, "
            f"path: {ts_escape(ep['path'])}, auth: {ts_escape(ep['auth'])}, "
            f"requiresCsrfHeader: {'true' if ep['requiresCsrfHeader'] else 'false'} }},"
        )
    lines.append("} as const satisfies Record<string, ApiEndpointSpec>;")
    lines.append("")

    lines.append("export const API_ERRORS = {")
    for e in api["errors"]:
        lines.append(f"  {e['id']}: {{ status: {e['status']}, code: {ts_escape(e['code'])} }},")
    lines.append("} as const;")
    lines.append("")
    lines.append("export type ApiErrorCode = (typeof API_ERRORS)[keyof typeof API_ERRORS]['code'];")
    lines.append("")
    enum_types: dict[tuple[str, str], str] = {}
    for mname, mfields in api["models"].items():
        for f in mfields:
            if f.get("enum"):
                enum_name = f"{to_pascal_case(mname)}{to_pascal_case(f['key'])}"
                enum_types[(mname, f["key"])] = enum_name
                values = " | ".join(ts_escape(v) for v in f["enum"])
                lines.append(f"export type {enum_name} = {values};")
    if enum_types:
        lines.append("")
    for mname, mfields in api["models"].items():
        lines.append(f"export interface {to_pascal_case(mname)} {{")
        for f in mfields:
            opt = "?" if f.get("optional") else ""
            ftype = f["type"]
            if ftype.endswith("[]"):
                item_type = ftype[:-2]
                ts_type = f"{TS_MODEL_TYPES[item_type] if item_type in TS_MODEL_TYPES else to_pascal_case(item_type)}[]"
            else:
                ts_type = enum_types.get((mname, f["key"]), TS_MODEL_TYPES[ftype])
            lines.append(f"  {f['key']}{opt}: {ts_type};")
        lines.append("}")
        lines.append("")
    return "\n".join(lines)


def write_or_check(path: pathlib.Path, content: str, check_only: bool) -> tuple[bool, str]:
    normalized = content.replace("\r\n", "\n")
    existing = path.read_text(encoding="utf-8").replace("\r\n", "\n") if path.is_file() else None
    rel = path.relative_to(REPO_ROOT).as_posix()
    if check_only:
        if existing != normalized:
            return False, f"Out of date: {rel}"
        return True, f"OK: {rel}"
    if existing != normalized:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(normalized, encoding="utf-8", newline="\n")
        return True, f"Updated: {rel}"
    return True, f"Unchanged: {rel}"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Validate schemas and verify generated outputs are up to date")
    args = parser.parse_args()

    cfg = json.loads(CONFIG_SCHEMA_PATH.read_text(encoding="utf-8"))
    api = json.loads(API_SCHEMA_PATH.read_text(encoding="utf-8"))

    errors = validate_config_schema(cfg) + validate_api_schema(api)
    if errors:
        print("[SCHEMA] Validation failed:", file=sys.stderr)
        for err in errors:
            print(f"  - {err}", file=sys.stderr)
        return 1

    targets = [
        (FW_CONFIG_H, generate_fw_config_h(cfg)),
        (FW_CONFIG_CPP, generate_fw_config_cpp(cfg)),
        (FW_API_H, generate_fw_api_h(api)),
        (WEB_SCHEMA_TS, generate_web_ts(cfg, api)),
    ]

    all_ok = True
    for path, content in targets:
        ok, msg = write_or_check(path, content, args.check)
        print(f"[SCHEMA] {msg}")
        if not ok:
            all_ok = False

    if not all_ok:
        print("[SCHEMA] Run `python tools/gen_schema.py` to regenerate.", file=sys.stderr)
        return 1

    print(
        f"[SCHEMA] Validated config v{cfg['schemaVersion']} ({len(cfg['fields'])} fields) "
        f"and API v{api['apiVersion']} ({len(api['endpoints'])} endpoints)."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
