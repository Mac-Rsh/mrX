#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""
HTC Binding Validator - Schema-driven hardware configuration checking.

Validates semantic hardware tree nodes against loaded `*.binding.toml` schemas,
reporting missing required properties, type/range/enum errors, tuple layout
mismatches, reference target mismatches, cross-property constraints, and
suspected property typos.

@copyright (c) 2024-2026, MacRsh

@license SPDX-License-Identifier: Apache-2.0
"""

from __future__ import annotations

from dataclasses import dataclass, replace

from ..common import (
    ArrayMode,
    ArrayValue,
    ByteStringValue,
    Diagnostics,
    EmptyValue,
    ErrorCode,
    ExpressionValue,
    FloatValue,
    IdentifierValue,
    NumberValue,
    ReferenceValue,
    SourceSpan,
    StringValue,
    ValueExpr,
)
from ..frontend.conditions import ConditionEvaluator
from ..semantic import HardNode, HardTree, ReferenceResolver
from .binding_schema import (
    BUILTIN_NODE_PROPERTIES,
    BindingRegistry,
    BindingSchema,
    ElementSchema,
    PropertySchema,
)


@dataclass(frozen=True)
class _Issue:
    """Deferred validation issue used to pick the best error on union types."""

    code: ErrorCode
    message: str
    span: SourceSpan | None
    is_type_error: bool = False
    note: str | None = None


def _levenshtein(left: str, right: str) -> int:
    """Compute Levenshtein edit distance between two strings."""
    if left == right:
        return 0
    if not left:
        return len(right)
    if not right:
        return len(left)
    prev = list(range(len(right) + 1))
    for i, ch_l in enumerate(left, start=1):
        curr = [i]
        for j, ch_r in enumerate(right, start=1):
            cost = 0 if ch_l == ch_r else 1
            curr.append(min(
                prev[j] + 1,
                curr[j - 1] + 1,
                prev[j - 1] + cost,
            ))
        prev = curr
    return prev[-1]


class BindingValidator:
    """Validates a `HardTree` against a `BindingRegistry`."""

    NODE_ALIASES_PATH = "/aliases"

    def __init__(
        self,
        diagnostics: Diagnostics,
        registry: BindingRegistry,
        *,
        require_binding: bool = False,
        strict_bindings: bool = False,
    ) -> None:
        self.diagnostics = diagnostics
        self.registry = registry
        self.require_binding = require_binding
        self.strict_bindings = strict_bindings
        self._cond_eval = ConditionEvaluator()
        self._node_bindings: dict[str, BindingSchema | None] = {}
        self._node_buses: dict[str, tuple[str, ...]] = {}
        self._node_child_bindings: dict[str, BindingSchema | None] = {}
        self._node_on_bus_error: dict[str, tuple[str, tuple[str, ...]]] = {}

    def validate(self, tree: HardTree) -> None:
        """Validate all enabled nodes in `tree` against loaded bindings."""
        # Pass 1: resolve every node's binding and advertised buses
        for node in tree.nodes:
            self._resolve_node_binding(tree, node)

        # Pass 2: validate each enabled node against its binding(s)
        for node in tree.nodes:
            if node.path == self.NODE_ALIASES_PATH or not node.enabled:
                continue
            self._validate_node(tree, node)

    def _resolve_node_binding(
        self,
        tree: HardTree,
        node: HardNode,
    ) -> BindingSchema | None:
        """Resolve and cache one node's primary binding and advertised buses."""
        if node.path in self._node_bindings:
            return self._node_bindings[node.path]

        parent_buses: tuple[str, ...] = ()
        parent_child_binding: BindingSchema | None = None
        if node.parent_path is not None:
            parent = tree.nodes_by_path.get(node.parent_path)
            if parent is not None:
                self._resolve_node_binding(tree, parent)
                parent_buses = self._node_buses.get(parent.path, ())
                parent_child_binding = self._node_child_bindings.get(
                    parent.path)

        binding: BindingSchema | None = None
        if node.compatible:
            binding, matched_compat, required_buses = (
                self.registry.resolve_for_node(node.compatible, parent_buses)
            )
            if binding is None and required_buses and matched_compat:
                self._node_on_bus_error[node.path] = (
                    matched_compat, required_buses)

        self._node_bindings[node.path] = binding

        buses: list[str] = []
        if binding is not None:
            buses.extend(binding.bus)
        if parent_child_binding is not None:
            buses.extend(parent_child_binding.bus)
        self._node_buses[node.path] = tuple(dict.fromkeys(buses))

        # Resolve child-binding for this node's children
        child_spec = (binding.child_binding if binding is not None
                      else (parent_child_binding.child_binding
                            if parent_child_binding is not None else None))
        resolved_child: BindingSchema | None = None
        if isinstance(child_spec, BindingSchema):
            resolved_child = child_spec
        elif isinstance(child_spec, str):
            resolved_child = self.registry.resolve_named(child_spec)
            if resolved_child is None:
                self.diagnostics.error(
                    ErrorCode.BINDING_INCLUDE_ERROR,
                    f"binding '{binding.source_path if binding else ''}': "
                    f"child-binding '{child_spec}' not found",
                )
        self._node_child_bindings[node.path] = resolved_child
        return binding

    def _validate_node(self, tree: HardTree, node: HardNode) -> None:
        """Validate one enabled node against its binding and parent child-binding."""
        binding = self._node_bindings.get(node.path)
        parent_child_binding = (
            self._node_child_bindings.get(node.parent_path)
            if node.parent_path is not None else None
        )

        # Unsatisfied `on-bus` constraint
        on_bus_err = self._node_on_bus_error.get(node.path)
        if on_bus_err is not None:
            compat, required_buses = on_bus_err
            bus_list = ", ".join(f"'{b}'" for b in required_buses)
            self._error_at(
                ErrorCode.BINDING_PROPERTY_CONSTRAINT,
                f"node '{node.path}' with compatible '{compat}' must be a "
                f"child of a bus node providing {bus_list}",
                node.span,
            )
            return

        if (binding is None and self.require_binding and node.compatible
                and node.path != "/"):
            compat_str = ", ".join(f"'{c}'" for c in node.compatible)
            self._error_at(
                ErrorCode.BINDING_NOT_FOUND,
                f"node '{node.path}': no binding found for compatible "
                f"{compat_str}",
                node.span,
            )

        if binding is not None:
            self._validate_against_schema(
                tree, node, binding,
                extra_known_props=(
                    set(parent_child_binding.properties)
                    if parent_child_binding is not None else set()
                ),
                extra_patterns=(
                    list(parent_child_binding.pattern_properties.values())
                    if parent_child_binding is not None else []
                ),
            )
        if parent_child_binding is not None:
            self._validate_against_schema(
                tree, node, parent_child_binding,
                extra_known_props=(
                    set(binding.properties) if binding is not None else set()
                ),
                extra_patterns=(
                    list(binding.pattern_properties.values())
                    if binding is not None else []
                ),
            )

    @staticmethod
    def _norm_prop(name: str) -> str:
        """Normalize '-' and '_' since HTC lowers both to identical C macros."""
        return name.replace("_", "-")

    def _validate_against_schema(
        self,
        tree: HardTree,
        node: HardNode,
        schema: BindingSchema,
        *,
        extra_known_props: set[str],
        extra_patterns: list,
    ) -> None:
        """Apply one `BindingSchema` to `node`."""
        props_by_norm = {
            self._norm_prop(prop.name): prop for prop in node.properties
        }
        present_norm = set(props_by_norm.keys())
        schema_by_norm = {
            self._norm_prop(name): (name, prop_schema)
            for name, prop_schema in schema.properties.items()
        }
        extra_known_norm = {self._norm_prop(name) for name in extra_known_props}

        # 1. Required properties
        for prop_name, prop_schema in schema.properties.items():
            if prop_schema.required and self._norm_prop(prop_name) not in present_norm:
                diag = self._error_at(
                    ErrorCode.BINDING_MISSING_PROPERTY,
                    f"node '{node.path}': missing required property "
                    f"'{prop_name}' (binding '{schema.display_name}')",
                    node.span,
                )
                if prop_schema.description:
                    diag.add_note(prop_schema.description)

        # 2. one-of groups (exactly one must be present)
        for group in schema.one_of:
            matched = [
                name for name in group
                if self._norm_prop(name) in present_norm
            ]
            group_str = ", ".join(f"'{name}'" for name in group)
            if len(matched) == 0:
                self._error_at(
                    ErrorCode.BINDING_PROPERTY_CONSTRAINT,
                    f"node '{node.path}': must define exactly one of "
                    f"{group_str} (binding '{schema.display_name}')",
                    node.span,
                )
            elif len(matched) > 1:
                matched_str = ", ".join(f"'{name}'" for name in matched)
                second = props_by_norm[self._norm_prop(matched[1])]
                self._error_at(
                    ErrorCode.BINDING_PROPERTY_CONSTRAINT,
                    f"node '{node.path}': properties {matched_str} are "
                    f"mutually exclusive (one-of {group_str})",
                    second.span or node.span,
                )

        # 3. any-of groups (at least one must be present)
        for group in schema.any_of:
            if not any(self._norm_prop(name) in present_norm for name in group):
                group_str = ", ".join(f"'{name}'" for name in group)
                self._error_at(
                    ErrorCode.BINDING_PROPERTY_CONSTRAINT,
                    f"node '{node.path}': must define at least one of "
                    f"{group_str} (binding '{schema.display_name}')",
                    node.span,
                )

        # 4. Validate present properties
        all_declared_names = sorted(
            set(schema.properties.keys()) | extra_known_props)
        for prop in node.properties:
            prop_norm = self._norm_prop(prop.name)
            matched_entry = schema_by_norm.get(prop_norm)
            prop_schema = matched_entry[1] if matched_entry is not None else None
            if prop_schema is None:
                prop_schema = self._match_pattern(
                    prop.name, schema.pattern_properties.values())
            if prop_schema is None and prop_norm != prop.name:
                prop_schema = self._match_pattern(
                    prop_norm, schema.pattern_properties.values())

            if prop_schema is None:
                if (prop.name in BUILTIN_NODE_PROPERTIES
                        or prop_norm in extra_known_norm
                        or self._match_pattern(
                            prop.name, extra_patterns) is not None
                        or (prop_norm != prop.name
                            and self._match_pattern(
                                prop_norm, extra_patterns) is not None)):
                    continue
                self._handle_unknown_property(
                    node, prop.name, prop.span, schema, all_declared_names)
                continue

            # requires / conflicts
            if prop_schema.requires:
                for req_name in prop_schema.requires:
                    if self._norm_prop(req_name) not in present_norm:
                        self._error_at(
                            ErrorCode.BINDING_PROPERTY_CONSTRAINT,
                            f"node '{node.path}': property '{prop.name}' "
                            f"requires property '{req_name}'",
                            prop.span or node.span,
                        )
            if prop_schema.conflicts:
                for conflict_name in prop_schema.conflicts:
                    if self._norm_prop(conflict_name) in present_norm:
                        self._error_at(
                            ErrorCode.BINDING_PROPERTY_CONSTRAINT,
                            f"node '{node.path}': property '{prop.name}' "
                            f"conflicts with property '{conflict_name}'",
                            prop.span or node.span,
                        )

            # Value validation
            issues = self._check_property_value(
                tree, node, prop.name, prop.value, prop.span, prop_schema)
            if not issues:
                issues.extend(self._check_conditional_ranges(
                    tree, node, prop.name, prop.value, prop.span,
                    prop_schema, present_norm))
            for issue in issues:
                diag = self._error_at(issue.code, issue.message, issue.span)
                if issue.note:
                    diag.add_note(issue.note)

    def _check_conditional_ranges(
        self,
        tree: HardTree,
        node: HardNode,
        prop_name: str,
        value: ValueExpr,
        prop_span: SourceSpan | None,
        schema: PropertySchema,
        present_norm: set[str],
    ) -> list[_Issue]:
        """Check additional numeric bounds for present trigger properties."""
        issues: list[_Issue] = []
        for rule in schema.range_when or ():
            if self._norm_prop(rule.property_name) not in present_norm:
                continue

            conditional = replace(
                schema, enum=None, min_value=rule.min_value,
                max_value=rule.max_value)
            rule_issues = self._check_property_value(
                tree, node, prop_name, value, prop_span, conditional)
            note = f"range-when: '{rule.property_name}' is present"
            for issue in rule_issues:
                issues.append(replace(issue, note=note))
        return issues

    @staticmethod
    def _match_pattern(prop_name: str, pattern_schemas) -> PropertySchema | None:
        for pat in pattern_schemas:
            if pat.pattern.fullmatch(prop_name):
                return pat.schema
        return None

    def _handle_unknown_property(
        self,
        node: HardNode,
        prop_name: str,
        span: SourceSpan | None,
        schema: BindingSchema,
        declared_names: list[str],
    ) -> None:
        """Handle an undeclared property: strict error or typo warning."""
        suggestion = self._suggest_typo(prop_name, declared_names)
        if self.strict_bindings and not schema.allow_extra_properties:
            msg = (
                f"node '{node.path}': unknown property '{prop_name}' for "
                f"binding '{schema.display_name}'"
            )
            if suggestion is not None:
                msg += f"; did you mean '{suggestion}'?"
            self._error_at(
                ErrorCode.BINDING_UNKNOWN_PROPERTY, msg, span or node.span)
            return

        if suggestion is not None:
            self._warn_at(
                ErrorCode.BINDING_UNKNOWN_PROPERTY,
                f"node '{node.path}': unknown property '{prop_name}' for "
                f"binding '{schema.display_name}'; did you mean "
                f"'{suggestion}'?",
                span or node.span,
            )

    @staticmethod
    def _suggest_typo(prop_name: str, candidates: list[str]) -> str | None:
        """Return a likely intended property name if `prop_name` looks like a typo."""
        if not candidates:
            return None

        # Exact match after normalizing '_' <-> '-'
        normalized = prop_name.replace("_", "-")
        for candidate in candidates:
            if candidate != prop_name and candidate.replace("_", "-") == normalized:
                return candidate

        if len(prop_name) < 4:
            return None

        best: str | None = None
        best_dist = 999
        for candidate in candidates:
            max_len = max(len(prop_name), len(candidate))
            if abs(len(prop_name) - len(candidate)) > 2:
                continue
            dist = _levenshtein(prop_name, candidate)
            max_allowed = 1 if max_len < 7 else 2
            similarity = 1.0 - (dist / max_len)
            if dist <= max_allowed and similarity >= 0.78 and dist < best_dist:
                best = candidate
                best_dist = dist
        return best

    def _check_property_value(
        self,
        tree: HardTree,
        node: HardNode,
        prop_name: str,
        value: ValueExpr,
        prop_span: SourceSpan | None,
        schema: PropertySchema,
    ) -> list[_Issue]:
        """Validate a property value against a single or union `PropertySchema`."""
        types = schema.types or ("any",)
        span = value.span or prop_span or node.span
        if "any" in types:
            return []

        best_non_type_issues: list[_Issue] | None = None
        first_issues: list[_Issue] | None = None

        for candidate_type in types:
            issues = self._check_single_type(
                tree, node, prop_name, value, span, candidate_type, schema)
            if not issues:
                return []
            if first_issues is None:
                first_issues = issues
            if (best_non_type_issues is None
                    and any(not item.is_type_error for item in issues)):
                best_non_type_issues = issues

        if len(types) == 1:
            return first_issues or []
        if best_non_type_issues is not None:
            return best_non_type_issues
        expected = " or ".join(types)
        return [_Issue(
            ErrorCode.BINDING_PROPERTY_TYPE,
            f"node '{node.path}': property '{prop_name}' expects {expected}, "
            f"got {self._describe_value(value)}",
            span,
            is_type_error=True,
        )]

    def _check_single_type(
        self,
        tree: HardTree,
        node: HardNode,
        prop_name: str,
        value: ValueExpr,
        span: SourceSpan | None,
        expected_type: str,
        schema: PropertySchema,
    ) -> list[_Issue]:
        """Validate a property value against one concrete binding type."""
        ctx = f"node '{node.path}': property '{prop_name}'"

        if expected_type == "bool":
            if isinstance(value, EmptyValue):
                return []
            return [_Issue(
                ErrorCode.BINDING_PROPERTY_TYPE,
                f"{ctx} expects a boolean flag (no value), got "
                f"{self._describe_value(value)}",
                span,
                is_type_error=True,
            )]

        if expected_type == "bytes":
            if isinstance(value, ByteStringValue):
                return self._check_count_bounds(
                    ctx, len(value.values), "byte(s)", span, schema)
            if (isinstance(value, ArrayValue)
                    and value.mode == ArrayMode.INLINE):
                issues = self._check_count_bounds(
                    ctx, len(value.elements), "byte(s)", span, schema)
                for idx, elem in enumerate(value.elements):
                    if isinstance(elem, NumberValue):
                        if not (0 <= elem.value <= 0xFF):
                            issues.append(_Issue(
                                ErrorCode.BINDING_PROPERTY_VALUE,
                                f"{ctx}[{idx}] byte value {elem.value} must "
                                "be in range 0..255",
                                elem.span or span,
                            ))
                    else:
                        issues.append(_Issue(
                            ErrorCode.BINDING_PROPERTY_TYPE,
                            f"{ctx}[{idx}] expects byte integer (0..255), got "
                            f"{self._describe_value(elem)}",
                            elem.span or span,
                            is_type_error=True,
                        ))
                return issues
            return [_Issue(
                ErrorCode.BINDING_PROPERTY_TYPE,
                f"{ctx} expects a byte string ([...]), got "
                f"{self._describe_value(value)}",
                span,
                is_type_error=True,
            )]

        if expected_type in {"int", "float", "string", "ident", "ref"}:
            scalar = self._unwrap_scalar(value)
            if scalar is None:
                return [_Issue(
                    ErrorCode.BINDING_PROPERTY_TYPE,
                    f"{ctx} expects {expected_type}, got "
                    f"{self._describe_value(value)}",
                    span,
                    is_type_error=True,
                )]
            return self._check_scalar(
                tree, ctx, scalar, scalar.span or span, expected_type,
                enum=schema.enum,
                min_value=schema.min_value,
                max_value=schema.max_value,
                target_compatible=schema.target_compatible,
                target_bus=schema.target_bus,
            )

        if expected_type.endswith("-array") and expected_type != "tuple-array":
            elem_type = expected_type[:-len("-array")]
            return self._check_homogeneous_array(
                tree, ctx, value, span, elem_type, schema)

        if expected_type == "tuple":
            return self._check_tuple(tree, ctx, value, span, schema)

        if expected_type == "tuple-array":
            return self._check_tuple_array(tree, ctx, value, span, schema)

        return []

    @staticmethod
    def _unwrap_scalar(value: ValueExpr) -> ValueExpr | None:
        """Unwrap a 1-element expanded cell array `<x>` into its scalar."""
        if isinstance(value, ArrayValue):
            if (value.mode == ArrayMode.EXPANDED
                    and len(value.elements) == 1
                    and not isinstance(value.elements[0], ArrayValue)):
                return value.elements[0]
            return None
        return value

    def _check_scalar(
        self,
        tree: HardTree,
        ctx: str,
        value: ValueExpr,
        span: SourceSpan | None,
        expected_type: str,
        *,
        enum: tuple[int | float | str, ...] | None,
        min_value: int | float | None,
        max_value: int | float | None,
        target_compatible: tuple[str, ...] | None,
        target_bus: tuple[str, ...] | None,
    ) -> list[_Issue]:
        """Validate a single scalar `ValueExpr` against type and constraints."""
        if expected_type == "any":
            return []

        if expected_type == "int":
            numeric: int | None = None
            if isinstance(value, NumberValue):
                numeric = value.value
            elif isinstance(value, ExpressionValue):
                if self._cond_eval.is_integer_expression(value.text):
                    try:
                        numeric = self._cond_eval.evaluate_integer(value.text)
                    except ValueError:
                        numeric = None
                else:
                    # Symbolic C expression: accept type, skip static range
                    return []
            else:
                return [_Issue(
                    ErrorCode.BINDING_PROPERTY_TYPE,
                    f"{ctx} expects int, got {self._describe_value(value)}",
                    span,
                    is_type_error=True,
                )]
            if numeric is None:
                return []
            return self._check_numeric_constraints(
                ctx, numeric, span, enum=enum, min_value=min_value,
                max_value=max_value)

        if expected_type == "float":
            if isinstance(value, FloatValue):
                num: int | float = value.value
            elif isinstance(value, NumberValue):
                num = value.value
            else:
                return [_Issue(
                    ErrorCode.BINDING_PROPERTY_TYPE,
                    f"{ctx} expects float, got {self._describe_value(value)}",
                    span,
                    is_type_error=True,
                )]
            return self._check_numeric_constraints(
                ctx, num, span, enum=enum, min_value=min_value,
                max_value=max_value)

        if expected_type == "string":
            if not isinstance(value, StringValue):
                return [_Issue(
                    ErrorCode.BINDING_PROPERTY_TYPE,
                    f"{ctx} expects string, got {self._describe_value(value)}",
                    span,
                    is_type_error=True,
                )]
            if enum is not None and value.value not in enum:
                allowed = ", ".join(repr(item) for item in enum)
                return [_Issue(
                    ErrorCode.BINDING_PROPERTY_VALUE,
                    f"{ctx} value {value.value!r} is not in allowed enum "
                    f"[{allowed}]",
                    span,
                )]
            return []

        if expected_type == "ident":
            if not isinstance(value, IdentifierValue):
                return [_Issue(
                    ErrorCode.BINDING_PROPERTY_TYPE,
                    f"{ctx} expects C identifier, got "
                    f"{self._describe_value(value)}",
                    span,
                    is_type_error=True,
                )]
            if enum is not None and value.name not in enum:
                allowed = ", ".join(repr(item) for item in enum)
                return [_Issue(
                    ErrorCode.BINDING_PROPERTY_VALUE,
                    f"{ctx} identifier '{value.name}' is not in allowed enum "
                    f"[{allowed}]",
                    span,
                )]
            return []

        if expected_type == "ref":
            if not isinstance(value, ReferenceValue):
                return [_Issue(
                    ErrorCode.BINDING_PROPERTY_TYPE,
                    f"{ctx} expects node reference (&label), got "
                    f"{self._describe_value(value)}",
                    span,
                    is_type_error=True,
                )]
            return self._check_ref_target(
                tree, ctx, value, span, target_compatible, target_bus)

        return []

    @staticmethod
    def _check_numeric_constraints(
        ctx: str,
        numeric: int | float,
        span: SourceSpan | None,
        *,
        enum: tuple[int | float | str, ...] | None,
        min_value: int | float | None,
        max_value: int | float | None,
    ) -> list[_Issue]:
        issues: list[_Issue] = []
        if enum is not None and numeric not in enum:
            allowed = ", ".join(repr(item) for item in enum)
            issues.append(_Issue(
                ErrorCode.BINDING_PROPERTY_VALUE,
                f"{ctx} value {numeric} is not in allowed enum [{allowed}]",
                span,
            ))
        if min_value is not None and numeric < min_value:
            issues.append(_Issue(
                ErrorCode.BINDING_PROPERTY_VALUE,
                f"{ctx} value {numeric} is less than minimum {min_value}",
                span,
            ))
        if max_value is not None and numeric > max_value:
            issues.append(_Issue(
                ErrorCode.BINDING_PROPERTY_VALUE,
                f"{ctx} value {numeric} exceeds maximum {max_value}",
                span,
            ))
        return issues

    def _check_ref_target(
        self,
        tree: HardTree,
        ctx: str,
        ref: ReferenceValue,
        span: SourceSpan | None,
        target_compatible: tuple[str, ...] | None,
        target_bus: tuple[str, ...] | None,
    ) -> list[_Issue]:
        if not target_compatible and not target_bus:
            return []
        candidates = tree.reference_candidates.get(ref)
        if candidates is None:
            candidates = ReferenceResolver.candidates(
                tree, ref.reference, ref.is_path)
        if len(candidates) != 1:
            # Already reported by TreeValidator
            return []
        target_path = candidates[0]
        target = tree.nodes_by_path.get(target_path)
        if target is None:
            return []

        issues: list[_Issue] = []
        if target_compatible:
            if not any(c in target_compatible for c in target.compatible):
                expected = ", ".join(f"'{c}'" for c in target_compatible)
                actual = (", ".join(f"'{c}'" for c in target.compatible)
                          or "<none>")
                issues.append(_Issue(
                    ErrorCode.BINDING_TARGET_MISMATCH,
                    f"{ctx} references '{target_path}' (compatible {actual}), "
                    f"expected target compatible {expected}",
                    span,
                ))

        if target_bus:
            # Only enforce target-bus when the target node has a resolved
            # binding (or when target has no compatible at all)
            target_binding = self._node_bindings.get(target_path)
            actual_buses = self._node_buses.get(target_path, ())
            if target_binding is not None or not target.compatible:
                if not any(b in target_bus for b in actual_buses):
                    expected = ", ".join(f"'{b}'" for b in target_bus)
                    actual = (", ".join(f"'{b}'" for b in actual_buses)
                              or "<none>")
                    issues.append(_Issue(
                        ErrorCode.BINDING_TARGET_MISMATCH,
                        f"{ctx} references '{target_path}' (bus {actual}), "
                        f"expected target bus {expected}",
                        span,
                    ))
        return issues

    def _check_homogeneous_array(
        self,
        tree: HardTree,
        ctx: str,
        value: ValueExpr,
        span: SourceSpan | None,
        elem_type: str,
        schema: PropertySchema,
    ) -> list[_Issue]:
        items = self._extract_flat_items(value, elem_type)
        if items is None:
            return [_Issue(
                ErrorCode.BINDING_PROPERTY_TYPE,
                f"{ctx} expects {elem_type}-array, got "
                f"{self._describe_value(value)}",
                span,
                is_type_error=True,
            )]

        issues = self._check_count_bounds(
            ctx, len(items), "item(s)", span, schema)
        for idx, item in enumerate(items):
            issues.extend(self._check_scalar(
                tree,
                f"{ctx}[{idx}]",
                item,
                item.span or span,
                elem_type,
                enum=schema.enum,
                min_value=schema.min_value,
                max_value=schema.max_value,
                target_compatible=schema.target_compatible,
                target_bus=schema.target_bus,
            ))
        return issues

    def _extract_flat_items(
        self,
        value: ValueExpr,
        elem_type: str,
    ) -> list[ValueExpr] | None:
        """Flatten DTS cell arrays / comma lists / inline arrays into elements."""
        if isinstance(value, (EmptyValue, ByteStringValue)):
            return None
        if isinstance(value, ArrayValue):
            if value.mode == ArrayMode.INLINE:
                if elem_type not in {"int", "float"}:
                    return None
                if any(isinstance(e, ArrayValue) for e in value.elements):
                    return None
                return list(value.elements)
            items: list[ValueExpr] = []
            for element in value.elements:
                if isinstance(element, ArrayValue):
                    if element.mode != ArrayMode.EXPANDED:
                        return None
                    nested = self._extract_flat_items(element, elem_type)
                    if nested is None:
                        return None
                    items.extend(nested)
                else:
                    items.append(element)
            return items
        return [value]

    def _check_tuple(
        self,
        tree: HardTree,
        ctx: str,
        value: ValueExpr,
        span: SourceSpan | None,
        schema: PropertySchema,
    ) -> list[_Issue]:
        elements_schema = schema.elements or ()
        if not isinstance(value, ArrayValue) or value.mode != ArrayMode.EXPANDED:
            if (len(elements_schema) >= 1
                    and self._min_tuple_len(elements_schema) <= 1
                    and not isinstance(value, (EmptyValue, ByteStringValue))):
                return self._check_tuple_group(
                    tree, ctx, [value], span, elements_schema)
            return [_Issue(
                ErrorCode.BINDING_PROPERTY_TYPE,
                f"{ctx} expects tuple (<...>), got "
                f"{self._describe_value(value)}",
                span,
                is_type_error=True,
            )]
        if any(isinstance(e, ArrayValue) and e.mode == ArrayMode.EXPANDED
               for e in value.elements):
            return [_Issue(
                ErrorCode.BINDING_PROPERTY_TYPE,
                f"{ctx} expects a single tuple, got multiple tuple groups",
                span,
                is_type_error=True,
            )]
        return self._check_tuple_group(
            tree, ctx, value.elements, span, elements_schema)

    def _check_tuple_array(
        self,
        tree: HardTree,
        ctx: str,
        value: ValueExpr,
        span: SourceSpan | None,
        schema: PropertySchema,
    ) -> list[_Issue]:
        elements_schema = schema.elements or ()
        groups: list[tuple[list[ValueExpr], SourceSpan | None]] = []

        if isinstance(value, ArrayValue) and value.mode == ArrayMode.EXPANDED:
            if not value.elements:
                groups = []
            elif any(isinstance(e, ArrayValue) and e.mode == ArrayMode.EXPANDED
                     for e in value.elements):
                for sub in value.elements:
                    if isinstance(sub, ArrayValue) and sub.mode == ArrayMode.EXPANDED:
                        groups.append((list(sub.elements), sub.span or span))
                    else:
                        groups.append(([sub], sub.span or span))
            else:
                groups.append((list(value.elements), value.span or span))
        elif (not isinstance(value, (EmptyValue, ByteStringValue))
              and self._min_tuple_len(elements_schema) <= 1):
            groups.append(([value], value.span or span))
        else:
            return [_Issue(
                ErrorCode.BINDING_PROPERTY_TYPE,
                f"{ctx} expects tuple-array (<...>, <...>), got "
                f"{self._describe_value(value)}",
                span,
                is_type_error=True,
            )]

        issues = self._check_count_bounds(
            ctx, len(groups), "entry/entries", span, schema)
        for group_idx, (group_elems, group_span) in enumerate(groups):
            issues.extend(self._check_tuple_group(
                tree,
                f"{ctx}[{group_idx}]",
                group_elems,
                group_span,
                elements_schema,
            ))
        return issues

    @staticmethod
    def _min_tuple_len(elements_schema: tuple[ElementSchema, ...]) -> int:
        return sum(1 for elem in elements_schema if not elem.optional)

    def _check_tuple_group(
        self,
        tree: HardTree,
        ctx: str,
        actual: list[ValueExpr],
        span: SourceSpan | None,
        elements_schema: tuple[ElementSchema, ...],
    ) -> list[_Issue]:
        min_len = self._min_tuple_len(elements_schema)
        max_len = len(elements_schema)
        if not (min_len <= len(actual) <= max_len):
            expected = (str(min_len) if min_len == max_len
                        else f"{min_len}..{max_len}")
            return [_Issue(
                ErrorCode.BINDING_PROPERTY_TYPE,
                f"{ctx} expects {expected} element(s), got {len(actual)}",
                span,
                is_type_error=True,
            )]

        issues: list[_Issue] = []
        for idx, (val, elem_schema) in enumerate(zip(actual, elements_schema)):
            elem_ctx = f"{ctx} element #{idx}"
            elem_span = val.span or span
            elem_issues = self._check_tuple_element(
                tree, elem_ctx, val, elem_span, elem_schema)
            issues.extend(elem_issues)
        return issues

    def _check_tuple_element(
        self,
        tree: HardTree,
        ctx: str,
        value: ValueExpr,
        span: SourceSpan | None,
        elem_schema: ElementSchema,
    ) -> list[_Issue]:
        if "any" in elem_schema.types:
            return []

        best_non_type: list[_Issue] | None = None
        first_issues: list[_Issue] | None = None
        for candidate_type in elem_schema.types:
            issues = self._check_scalar(
                tree, ctx, value, span, candidate_type,
                enum=elem_schema.enum,
                min_value=elem_schema.min_value,
                max_value=elem_schema.max_value,
                target_compatible=elem_schema.target_compatible,
                target_bus=elem_schema.target_bus,
            )
            if not issues:
                return []
            if first_issues is None:
                first_issues = issues
            if (best_non_type is None
                    and any(not item.is_type_error for item in issues)):
                best_non_type = issues

        if len(elem_schema.types) == 1:
            return first_issues or []
        if best_non_type is not None:
            return best_non_type
        expected = " or ".join(elem_schema.types)
        return [_Issue(
            ErrorCode.BINDING_PROPERTY_TYPE,
            f"{ctx} expects {expected}, got {self._describe_value(value)}",
            span,
            is_type_error=True,
        )]

    @staticmethod
    def _check_count_bounds(
        ctx: str,
        actual_count: int,
        unit: str,
        span: SourceSpan | None,
        schema: PropertySchema,
    ) -> list[_Issue]:
        issues: list[_Issue] = []
        if schema.length is not None and actual_count != schema.length:
            issues.append(_Issue(
                ErrorCode.BINDING_PROPERTY_VALUE,
                f"{ctx} expects exactly {schema.length} {unit}, got "
                f"{actual_count}",
                span,
            ))
        if schema.min_items is not None and actual_count < schema.min_items:
            issues.append(_Issue(
                ErrorCode.BINDING_PROPERTY_VALUE,
                f"{ctx} expects at least {schema.min_items} {unit}, got "
                f"{actual_count}",
                span,
            ))
        if schema.max_items is not None and actual_count > schema.max_items:
            issues.append(_Issue(
                ErrorCode.BINDING_PROPERTY_VALUE,
                f"{ctx} expects at most {schema.max_items} {unit}, got "
                f"{actual_count}",
                span,
            ))
        return issues

    @staticmethod
    def _describe_value(value: ValueExpr) -> str:
        """Return a human-readable summary of a `ValueExpr` kind."""
        if isinstance(value, EmptyValue):
            return "boolean flag"
        if isinstance(value, StringValue):
            return f"string ({value.value!r})"
        if isinstance(value, NumberValue):
            return f"int ({value.original})"
        if isinstance(value, FloatValue):
            return f"float ({value.original})"
        if isinstance(value, IdentifierValue):
            return f"identifier ('{value.name}')"
        if isinstance(value, ExpressionValue):
            return f"expression ({value.text})"
        if isinstance(value, ReferenceValue):
            return f"reference (&{value.reference})"
        if isinstance(value, ByteStringValue):
            return f"byte string (len={len(value.values)})"
        if isinstance(value, ArrayValue):
            kind = ("inline array" if value.mode == ArrayMode.INLINE
                    else "cell array")
            return f"{kind} (len={len(value.elements)})"
        return type(value).__name__

    def _error_at(self, code: ErrorCode, message: str,
                  span: SourceSpan | None):
        diagnostic = self.diagnostics.error(code, message)
        if span is not None:
            diagnostic.with_source_span(span)
        return diagnostic

    def _warn_at(self, code: ErrorCode, message: str,
                 span: SourceSpan | None):
        diagnostic = self.diagnostics.warning(code, message)
        if span is not None:
            diagnostic.with_source_span(span)
        return diagnostic
