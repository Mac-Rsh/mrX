#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
Kconfig module requirement loading, merging, application, and validation.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
import re
import tomllib

_ALLOWED_TOP_KEYS = frozenset({"module", "mrx_min_version", "enable", "min"})
_SYMBOL_RE = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
_VERSION_RE = re.compile(r"^(\d+)\.(\d+)\.(\d+)$")
_HEADER_VERSION_RE = re.compile(
    r"#define\s+MR_VERSION_(MAJOR|MINOR|PATCH)\s+\((\d+)U\)"
)


@dataclass(slots=True, frozen=True)
class RequirementSpec:
    """Validated requirements declared by one external module."""

    module: str
    source: Path
    mrx_min_version: tuple[int, int, int] | None
    enable: dict[str, bool]
    minimum: dict[str, int]


@dataclass(slots=True, frozen=True)
class MergedRequirements:
    """Merged requirements across all supplied module files."""

    specs: tuple[RequirementSpec, ...]
    enable: dict[str, tuple[bool, tuple[str, ...]]]
    minimum: dict[str, tuple[int, tuple[str, ...]]]


def load_requirements(paths: list[Path]) -> MergedRequirements:
    """Load, validate, and merge module requirement TOML files."""
    specs = tuple(_load_one(path) for path in paths)
    enable_values: dict[str, bool] = {}
    enable_owners: dict[str, list[str]] = {}
    min_values: dict[str, int] = {}
    min_owners: dict[str, list[str]] = {}

    for spec in specs:
        for symbol, expected in spec.enable.items():
            if symbol in min_values:
                owner = ", ".join(min_owners[symbol])
                raise ValueError(
                    f"Requirement conflict for {symbol}: "
                    f"'{spec.module}' declares it in [enable], "
                    f"while '{owner}' declares it in [min]"
                )
            if symbol in enable_values and enable_values[symbol] != expected:
                owner = ", ".join(enable_owners[symbol])
                raise ValueError(
                    f"Requirement conflict for {symbol}: "
                    f"'{owner}' requires {str(enable_values[symbol]).lower()}, "
                    f"while '{spec.module}' requires {str(expected).lower()}"
                )
            enable_values[symbol] = expected
            owners = enable_owners.setdefault(symbol, [])
            if spec.module not in owners:
                owners.append(spec.module)

        for symbol, min_val in spec.minimum.items():
            if symbol in enable_values:
                owner = ", ".join(enable_owners[symbol])
                raise ValueError(
                    f"Requirement conflict for {symbol}: "
                    f"'{spec.module}' declares it in [min], "
                    f"while '{owner}' declares it in [enable]"
                )
            if symbol not in min_values or min_val > min_values[symbol]:
                min_values[symbol] = min_val
                min_owners[symbol] = [spec.module]
            elif min_val == min_values[symbol] and spec.module not in min_owners[symbol]:
                min_owners[symbol].append(spec.module)

    return MergedRequirements(
        specs=specs,
        enable={
            sym: (enable_values[sym], tuple(enable_owners[sym]))
            for sym in enable_values
        },
        minimum={
            sym: (min_values[sym], tuple(min_owners[sym]))
            for sym in min_values
        },
    )


def check_mrx_version(merged: MergedRequirements, project_root: Path) -> None:
    """Verify that current mrX version satisfies every mrx_min_version."""
    versioned = [spec for spec in merged.specs if spec.mrx_min_version is not None]
    if not versioned:
        return

    current = _read_mrx_version(project_root)
    errors: list[str] = []
    for spec in versioned:
        assert spec.mrx_min_version is not None
        if current < spec.mrx_min_version:
            req_str = ".".join(str(part) for part in spec.mrx_min_version)
            cur_str = ".".join(str(part) for part in current)
            errors.append(
                f"Module '{spec.module}' requires mrX >= {req_str}, "
                f"but current mrX is {cur_str}"
            )
    if errors:
        raise ValueError("\n".join(errors))


def apply_requirements(kconf: object, merged: MergedRequirements) -> None:
    """Apply required boolean switches and integer minimums onto a Kconfig object."""
    import kconfiglib

    _validate_symbol_definitions(kconf, merged)

    max_passes = max(len(merged.enable) + len(merged.minimum), 1) + 2
    for _ in range(max_passes):
        changed = False
        # Enable 'y' first so dependent symbols become visible in the same pass.
        for expected_target in (True, False):
            target = "y" if expected_target else "n"
            for sym_name, (expected, _) in merged.enable.items():
                if expected is not expected_target:
                    continue
                sym = kconf.syms[sym_name]
                if sym.str_value != target:
                    before = sym.str_value
                    sym.set_value(target)
                    if sym.str_value != before:
                        changed = True

        for sym_name, (min_val, _) in merged.minimum.items():
            sym = kconf.syms[sym_name]
            if not sym.str_value:
                continue
            cur_val = _parse_int_symbol(sym, kconfiglib)
            if cur_val < min_val:
                target = hex(min_val) if sym.type == kconfiglib.HEX else str(min_val)
                before = sym.str_value
                sym.set_value(target)
                if sym.str_value != before:
                    changed = True

        if not changed:
            break


def validate_requirements(kconf: object, merged: MergedRequirements) -> None:
    """Verify that the resolved Kconfig state satisfies all merged requirements."""
    import kconfiglib

    _validate_symbol_definitions(kconf, merged)

    errors: list[str] = []
    for sym_name, (expected, owners) in merged.enable.items():
        sym = kconf.syms[sym_name]
        target = "y" if expected else "n"
        if sym.str_value != target:
            actual = sym.str_value if sym.str_value else "inactive"
            owner_text = ", ".join(owners)
            errors.append(
                f"Module '{owner_text}' requires {sym_name}={target}, "
                f"but effective value is '{actual}'"
            )

    for sym_name, (min_val, owners) in merged.minimum.items():
        sym = kconf.syms[sym_name]
        owner_text = ", ".join(owners)
        if not sym.str_value:
            errors.append(
                f"Module '{owner_text}' requires {sym_name} >= {min_val}, "
                "but symbol is inactive"
            )
            continue
        cur_val = _parse_int_symbol(sym, kconfiglib)
        if cur_val < min_val:
            errors.append(
                f"Module '{owner_text}' requires {sym_name} >= {min_val}, "
                f"but effective value is {cur_val}"
            )

    if errors:
        raise ValueError("\n".join(errors))


def _load_one(path: Path) -> RequirementSpec:
    try:
        with path.open("rb") as handle:
            data = tomllib.load(handle)
    except tomllib.TOMLDecodeError as exc:
        raise ValueError(f"Invalid requirement TOML file: {path} ({exc})") from exc

    unknown = sorted(set(data.keys()) - _ALLOWED_TOP_KEYS)
    if unknown:
        raise ValueError(
            f"Unknown key(s) {', '.join(unknown)} in requirement file: {path}"
        )

    module_raw = data.get("module", path.stem)
    if not isinstance(module_raw, str) or not module_raw.strip():
        raise ValueError(f"Invalid 'module' field in requirement file: {path}")
    module = module_raw.strip()

    min_ver: tuple[int, int, int] | None = None
    if "mrx_min_version" in data:
        ver_raw = data["mrx_min_version"]
        if not isinstance(ver_raw, str):
            raise ValueError(
                f"Invalid 'mrx_min_version' field in requirement file: {path}"
            )
        match = _VERSION_RE.fullmatch(ver_raw.strip())
        if match is None:
            raise ValueError(
                f"Invalid 'mrx_min_version' format '{ver_raw}' in {path} "
                "(expected MAJOR.MINOR.PATCH)"
            )
        min_ver = (int(match.group(1)), int(match.group(2)), int(match.group(3)))

    enable: dict[str, bool] = {}
    if "enable" in data:
        enable_raw = data["enable"]
        if not isinstance(enable_raw, dict):
            raise ValueError(f"Invalid '[enable]' table in requirement file: {path}")
        for sym, value in enable_raw.items():
            if not _SYMBOL_RE.fullmatch(sym):
                raise ValueError(
                    f"Invalid Kconfig symbol '{sym}' in [enable] ({path})"
                )
            if not isinstance(value, bool):
                raise ValueError(
                    f"Expected boolean for [enable].{sym} in {path}"
                )
            enable[sym] = value

    minimum: dict[str, int] = {}
    if "min" in data:
        min_raw = data["min"]
        if not isinstance(min_raw, dict):
            raise ValueError(f"Invalid '[min]' table in requirement file: {path}")
        for sym, value in min_raw.items():
            if not _SYMBOL_RE.fullmatch(sym):
                raise ValueError(
                    f"Invalid Kconfig symbol '{sym}' in [min] ({path})"
                )
            if not isinstance(value, int) or isinstance(value, bool):
                raise ValueError(
                    f"Expected integer for [min].{sym} in {path}"
                )
            minimum[sym] = value

    if min_ver is None and not enable and not minimum:
        raise ValueError(f"Empty requirement file (no constraints declared): {path}")

    return RequirementSpec(
        module=module,
        source=path,
        mrx_min_version=min_ver,
        enable=enable,
        minimum=minimum,
    )


def _read_mrx_version(project_root: Path) -> tuple[int, int, int]:
    header = project_root / "include" / "mrX" / "kernel" / "mr_version.h"
    if not header.is_file():
        raise ValueError(
            f"Cannot verify mrx_min_version: version header not found at {header}"
        )
    text = header.read_text(encoding="utf-8")
    parts: dict[str, int] = {}
    for match in _HEADER_VERSION_RE.finditer(text):
        parts[match.group(1).lower()] = int(match.group(2))
    if not ({"major", "minor", "patch"} <= parts.keys()):
        raise ValueError(f"Failed to parse mrX version macros from {header}")
    return (parts["major"], parts["minor"], parts["patch"])


def _validate_symbol_definitions(kconf: object, merged: MergedRequirements) -> None:
    import kconfiglib

    errors: list[str] = []
    for sym_name, (_, owners) in merged.enable.items():
        owner_text = ", ".join(owners)
        sym = kconf.syms.get(sym_name)
        if sym is None:
            errors.append(
                f"Module '{owner_text}' requires unknown Kconfig symbol: {sym_name}"
            )
        elif sym.type not in (kconfiglib.BOOL, kconfiglib.TRISTATE):
            errors.append(
                f"Module '{owner_text}' declares non-boolean symbol "
                f"'{sym_name}' in [enable]"
            )

    for sym_name, (_, owners) in merged.minimum.items():
        owner_text = ", ".join(owners)
        sym = kconf.syms.get(sym_name)
        if sym is None:
            errors.append(
                f"Module '{owner_text}' requires unknown Kconfig symbol: {sym_name}"
            )
        elif sym.type not in (kconfiglib.INT, kconfiglib.HEX):
            errors.append(
                f"Module '{owner_text}' declares non-integer symbol "
                f"'{sym_name}' in [min]"
            )

    if errors:
        raise ValueError("\n".join(errors))


def _parse_int_symbol(sym: object, kconfiglib_mod: object) -> int:
    base = 16 if sym.type == kconfiglib_mod.HEX else 10
    return int(sym.str_value, base)
