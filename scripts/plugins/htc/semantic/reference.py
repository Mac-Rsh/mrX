#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
HTC Reference Resolver - Shared semantic reference lookup.

Provides one lookup implementation for validation and backend emission.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from .model import HardTree
from .paths import normalize_node_path


class ReferenceResolver:
    """Resolves label, path, and shorthand references against a hard tree."""

    @staticmethod
    def resolve(tree: HardTree, reference: str, is_path: bool) -> str | None:
        """Return the target if the reference resolves unambiguously."""
        candidates = ReferenceResolver.candidates(tree, reference, is_path)
        return candidates[0] if len(candidates) == 1 else None

    @staticmethod
    def candidates(tree: HardTree, reference: str, is_path: bool) -> tuple[str, ...]:
        """Find targets by path, label, root shorthand, then node name."""
        if not reference:
            return ()
        if is_path:
            path = normalize_node_path(reference)
            return (path,) if path in tree.nodes_by_path else ()

        target = ReferenceResolver.resolve_label(tree, reference)
        if target is not None:
            return (target,)
        if "/" in reference:
            return ()

        short = f"/{reference}"
        if short in tree.nodes_by_path:
            return (short,)

        return tuple(ReferenceResolver.find_by_name(tree, reference))

    @staticmethod
    def resolve_label(tree: HardTree, reference: str) -> str | None:
        """Resolve a label or a node path relative to a label."""
        label, separator, suffix = reference.partition("/")
        path = tree.labels.get(label)
        if path is not None and separator:
            path = normalize_node_path(f"{path.rstrip('/')}/{suffix}")
        return path if path in tree.nodes_by_path else None

    @staticmethod
    def find_by_name(tree: HardTree, name: str) -> list[str]:
        """Return all canonical paths whose node name equals ``name``."""
        return [node.path for node in tree.nodes
                if node.name == name]
