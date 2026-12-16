#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
First-party plugin catalog.

Plugins are loaded from this explicit list. Directory scanning and decorator
discovery are not used.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

_COMMAND_PLUGINS = {
    "echo": "plugins.commands",
    "kconfig": "plugins.kconfig",
    "htc": "plugins.htc",
    "platform": "plugins.platform",
    "sections": "plugins.sections",
    "mdk": "plugins.mdk",
}
BUILTIN_PLUGINS = tuple(dict.fromkeys(_COMMAND_PLUGINS.values()))


def plugins_for_command(command: str | None) -> tuple[str, ...]:
    """Keep the full catalog for discovery, aliases and interactive sessions."""
    if command == "--version":
        return ()
    module = _COMMAND_PLUGINS.get(command) if command else None
    return (module,) if module else BUILTIN_PLUGINS
