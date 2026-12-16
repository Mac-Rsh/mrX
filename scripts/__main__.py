#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
mrX command-line entry point (``python scripts`` / ``python -m scripts``).

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from pathlib import Path
import sys

_SCRIPTS_DIR = str(Path(__file__).resolve().parent)
if _SCRIPTS_DIR not in sys.path:
    sys.path.insert(0, _SCRIPTS_DIR)

from framework.application import run_cli


def main() -> int:
    """Run the mrX command-line interface."""
    return run_cli(sys.argv[1:])


if __name__ == "__main__":
    raise SystemExit(main())
