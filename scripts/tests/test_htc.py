#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""Unit tests for the HTC compiler plugin."""

from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

SCRIPTS_DIR = Path(__file__).resolve().parents[1]
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

from plugins.htc.common.diagnostics import Diagnostics
from plugins.htc.common.syntax import ArrayMode, ArrayValue, ByteStringValue
from plugins.htc.compiler import CompileOptions, HTCCompiler
from plugins.htc.frontend.conditions import ConditionEvaluator
from plugins.htc.frontend.directives import DefineDirective, DirectiveParser
from plugins.htc.frontend.lexer import Lexer
from plugins.htc.frontend.parser import Parser
from plugins.htc.semantic.builder import SemanticBuilder


class HTCTests(unittest.TestCase):
    """Regression tests for HTC preprocessor, parser, semantic, and codegen."""

    def test_directive_parser_tabs_and_escaped_quotes(self) -> None:
        parser = DirectiveParser()
        directive = parser.parse('#define\tFOO\t"a\\"b" // trailing comment')
        self.assertIsInstance(directive, DefineDirective)
        assert isinstance(directive, DefineDirective)
        self.assertEqual(directive.name, "FOO")
        self.assertEqual(directive.value, '"a\\"b"')

    def test_inactive_if_branch_not_evaluated_and_octal_condition(self) -> None:
        source = (
            "#if 0\n"
            "#if 1 / 0\n"
            "#endif\n"
            "#endif\n"
            "#if 010 == 8\n"
            "/ {\n"
            "    ok = 1;\n"
            "};\n"
            "#endif\n"
        )
        compiler = HTCCompiler()
        with tempfile.TemporaryDirectory() as tmp:
            input_path = Path(tmp) / "test.hts"
            output_path = Path(tmp) / "test.h"
            input_path.write_text(source, encoding="utf-8")
            result = compiler.compile(CompileOptions(
                input_path=input_path, output_path=output_path, use_cpp=False))
            self.assertFalse(result.diagnostics.has_errors(),
                             result.diagnostics.format_all())
            assert result.header_text is not None
            self.assertIn("__MR_HT_N_P_ok", result.header_text)

    def test_condition_short_circuit(self) -> None:
        evaluator = ConditionEvaluator()
        for expression, expected in (
            ("defined(BOARD_CLOCK) && (100 / BOARD_CLOCK > 1)", False),
            ("1 || (1 / 0)", True),
            ("0 && (1 % 0) || 1", True),
            ("1 ? 5 : (1 << -1)", True),
            ("0 ? (1 / 0) : (1 ? 42 : (1 % 0))", True),
            ("1 || UNKNOWN", True),
        ):
            with self.subTest(expression=expression):
                self.assertEqual(evaluator.evaluate(expression, {}), expected)
        for expression, expected in (
            ("0 && (1 / 0)", 0),
            ("1 || (1 / 0)", 1),
            ("0 ? 1 / 0 : 42", 42),
            ("1 ? 42 : (1 % 0)", 42),
        ):
            with self.subTest(expression=expression):
                self.assertEqual(evaluator.evaluate_integer(expression), expected)
        for expression in ("1 && (1 / 0)", "0 || (1 % 0)",
                           "0 ? 42 : 1 / 0", "1 || (2 + )"):
            with self.subTest(expression=expression):
                with self.assertRaises(ValueError):
                    evaluator.evaluate(expression, {})

        source = """
        /dts-v1/;
        #if defined(BOARD_CLOCK) && (100 / BOARD_CLOCK > 1)
        / { unexpected; };
        #endif
        / { value = <(0 ? 1 / 0 : 42)>; };
        """
        with tempfile.TemporaryDirectory() as tmp:
            entry = Path(tmp) / "board.hts"
            entry.write_text(source, encoding="utf-8")
            result = HTCCompiler().compile(CompileOptions(
                entry, entry.with_suffix(".h"), use_cpp=False))
            self.assertTrue(result.ok, result.diagnostics.format_all())
            definitions = dict(line.split(maxsplit=2)[1:]
                               for line in result.header_text.splitlines()
                               if line.startswith("#define __MR_HT_"))
            self.assertEqual(definitions["__MR_HT_N_P_value"], "0x2a")
            self.assertNotIn("__MR_HT_N_P_unexpected", definitions)

    def test_normalized_compatible_instances_are_unique(self) -> None:
        source = """
        / {
            adc0 {
                compatible = "adc_ads1x15", "adc,ads1x15", "demo,adc";
            };
            adc1 { compatible = "adc,ads1x15"; };
        };
        """
        with tempfile.TemporaryDirectory() as tmp:
            entry = Path(tmp) / "board.hts"
            entry.write_text(source, encoding="utf-8")
            result = HTCCompiler().compile(CompileOptions(
                entry, entry.with_suffix(".h"), use_cpp=False))
            self.assertTrue(result.ok, result.diagnostics.format_all())
            definitions = dict(line.split(maxsplit=2)[1:]
                               for line in result.header_text.splitlines()
                               if line.startswith("#define __MR_HT_"))
            prefix = "__MR_HT_N_S_INST_S_adc_ads1x15"
            self.assertEqual(definitions[f"{prefix}_NUM"], "2")
            self.assertEqual(definitions[f"{prefix}_S_0"], "__MR_HT_N_S_adc0")
            self.assertEqual(definitions[f"{prefix}_S_1"], "__MR_HT_N_S_adc1")
            self.assertNotIn(f"{prefix}_S_2", definitions)
            self.assertEqual(definitions["__MR_HT_N_S_INST_S_demo_adc_NUM"], "1")

    def test_unterminated_nested_conditionals_report_all_frames(self) -> None:
        source = "#if 1\n#if 1\n"
        compiler = HTCCompiler()
        with tempfile.TemporaryDirectory() as tmp:
            input_path = Path(tmp) / "unterminated.hts"
            output_path = Path(tmp) / "unterminated.h"
            input_path.write_text(source, encoding="utf-8")
            result = compiler.compile(CompileOptions(
                input_path=input_path, output_path=output_path, use_cpp=False))
            self.assertEqual(len(result.diagnostics.diagnostics), 2)

    def test_inline_array_vs_dts_bytestring_disambiguation(self) -> None:
        source = (
            "/ {\n"
            "    legacy = [10, 20];\n"
            "    bytes = [00 11 ff];\n"
            "};\n"
        )
        diagnostics = Diagnostics()
        tokens = Lexer(source, "<test>", diagnostics).tokenize()
        doc = Parser(tokens, diagnostics).parse()
        self.assertFalse(diagnostics.has_errors(), diagnostics.format_all())
        props = {prop.name: prop.value for prop in doc.roots[0].properties}
        self.assertIsInstance(props["legacy"], ArrayValue)
        assert isinstance(props["legacy"], ArrayValue)
        self.assertEqual(props["legacy"].mode, ArrayMode.INLINE)
        self.assertEqual(len(props["legacy"].elements), 2)
        self.assertIsInstance(props["bytes"], ByteStringValue)

    def test_delete_property_before_readd_in_root(self) -> None:
        source = (
            "/ {\n"
            "    x = 1;\n"
            "};\n"
            "/ {\n"
            "    /delete-property/ x;\n"
            "    x = 2;\n"
            "};\n"
        )
        diagnostics = Diagnostics()
        tokens = Lexer(source, "<test>", diagnostics).tokenize()
        doc = Parser(tokens, diagnostics).parse()
        tree = SemanticBuilder(diagnostics).build(doc)
        self.assertFalse(diagnostics.has_errors(), diagnostics.format_all())
        root = tree.nodes_by_path["/"]
        props = [p for p in root.properties if p.name == "x"]
        self.assertEqual(len(props), 1)

    def test_delete_property_before_readd_in_child_node(self) -> None:
        source = (
            "/ {\n"
            "    child {\n"
            "        /delete-property/ x;\n"
            "        x = 1;\n"
            "    };\n"
            "};\n"
        )
        diagnostics = Diagnostics()
        tokens = Lexer(source, "<test>", diagnostics).tokenize()
        doc = Parser(tokens, diagnostics).parse()
        tree = SemanticBuilder(diagnostics).build(doc)
        self.assertFalse(diagnostics.has_errors(), diagnostics.format_all())
        child = tree.nodes_by_path["/child"]
        self.assertEqual([p.name for p in child.properties], ["x"])

    def test_directive_inside_multiline_block_comment_ignored(self) -> None:
        source = (
            "/*\n"
            "#define IGNORED 1\n"
            "#if 1 / 0\n"
            "*/\n"
            "/ {\n"
            "    val = 1;\n"
            "};\n"
        )
        compiler = HTCCompiler()
        with tempfile.TemporaryDirectory() as tmp:
            input_path = Path(tmp) / "comment.hts"
            output_path = Path(tmp) / "comment.h"
            input_path.write_text(source, encoding="utf-8")
            result = compiler.compile(CompileOptions(
                input_path=input_path, output_path=output_path, use_cpp=False))
            self.assertFalse(result.diagnostics.has_errors(),
                             result.diagnostics.format_all())

    def test_prio_leading_zero_and_c_string_escapes(self) -> None:
        source = (
            "/ {\n"
            "    dev0 {\n"
            '        status = "prio(08)";\n'
            '        msg = "a\\0b\\x1b";\n'
            "    };\n"
            "};\n"
        )
        compiler = HTCCompiler()
        with tempfile.TemporaryDirectory() as tmp:
            input_path = Path(tmp) / "prio.hts"
            output_path = Path(tmp) / "prio.h"
            input_path.write_text(source, encoding="utf-8")
            result = compiler.compile(CompileOptions(
                input_path=input_path, output_path=output_path, use_cpp=False))
            self.assertFalse(result.diagnostics.has_errors(),
                             result.diagnostics.format_all())
            assert result.header_text is not None
            self.assertIn('MR_DRIVER_LEVEL_PRIO("8")', result.header_text)
            self.assertNotIn('MR_DRIVER_LEVEL_PRIO("08")', result.header_text)
            self.assertIn('"a\\0b\\x1b"', result.header_text)

    def test_disabled_node_cli_option_exports_queries_but_not_instances(self) -> None:
        source = """
        /dts-v1/;
        / {
            aliases { test-target = &child; };
            parent: bus {
                status = "disabled";
                child: device@1 {
                    compatible = "test,driver";
                    value = <7>;
                };
            };
            active: device@2 { compatible = "test,driver"; };
            failed: failed-device { status = "fail-selftest"; };
        };
        """
        with tempfile.TemporaryDirectory() as tmp:
            entry = Path(tmp) / "board.dts"
            output = Path(tmp) / "board.h"
            entry.write_text(source, encoding="utf-8")
            cli = (sys.executable, str(SCRIPTS_DIR), "htc", "--no-cpp",
                   "-i", str(entry), "-o", str(output))
            for flags in ((), ("--emit-disabled-nodes",)):
                with self.subTest(flags=flags):
                    run = subprocess.run([*cli, *flags], capture_output=True,
                                         text=True, timeout=10)
                    self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
                    header = output.read_text(encoding="utf-8")
                    for key in ("LABEL_S_parent", "LABEL_S_child", "LABEL_S_failed",
                                "ALIAS_S_test_target", "device_1_P_value"):
                        self.assertEqual(key in header, bool(flags), key)
                    self.assertRegex(header, r"INST_S_test_driver_NUM\s+1\b")
                    self.assertRegex(header, r"INST_S_test_driver_S_0\s+__MR_HT_N_S_device_2\b")
                    self.assertRegex(header, r"INST_S_DRIVER_NUM\s+1\b")

            entry.write_text(source + "&active { target = <&child>; };\n",
                             encoding="utf-8")
            compiler = HTCCompiler()
            for emit in (False, True):
                result = compiler.compile(CompileOptions(
                    entry, output, use_cpp=False, emit_disabled_nodes=emit))
                self.assertEqual(result.ok, emit, result.diagnostics.format_all())
                if emit:
                    self.assertRegex(result.header_text,
                                     r"target_E_0_I_0\s+__MR_HT_N_S_bus_S_device_1\b")

    def test_dts_values_and_native_includes(self) -> None:
        source = """
        /dts-v1/;
        /include/ "boards/common.dtsi"
        / { /include/ "props.dtsi" };
        """
        props = r"""
            #address-cells = <1>;
            prop_label: 3-byte? = [first: 00ff fa end:];
            cells = /bits/ 8 <begin: 010 (-1) ('A' + 1) 0x100 end_cell:>;
            wide = /bits/ 0x40 <(1 << 40)>;
            cell-expression = <((~0 >> 60) + 1)>;
            board-constant = <(BOARD_FLAGS | 1)>;
            mixed = <4 9>, "string", [fe], /bits/ 16 <0x1234>;
            escaped = "\377" "é";
        """
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            boards = directory / "boards"
            boards.mkdir()
            (boards / "common.dtsi").write_text(
                '/include/ "nested.dtsi"\n', encoding="utf-8")
            (boards / "nested.dtsi").write_text(
                '/ { payload = /incbin/("firmware.bin", (1 + 1), 2); };\n',
                encoding="utf-8")
            (boards / "firmware.bin").write_bytes(b"\x00\x11\x22\x33\x44")
            (directory / "props.dtsi").write_text(props, encoding="utf-8")
            entry = directory / "board.dts"
            entry.write_text(source, encoding="utf-8")
            for use_cpp in ((False, True) if shutil.which("gcc") or
                            shutil.which("clang") or shutil.which("cpp") else (False,)):
                with self.subTest(use_cpp=use_cpp):
                    result = HTCCompiler().compile(CompileOptions(
                        entry, directory / "out.h", use_cpp=use_cpp))
                    self.assertTrue(result.ok, result.diagnostics.format_all())
                    header = result.header_text
                    definitions = dict(line.split(maxsplit=2)[1:]
                                       for line in header.splitlines()
                                       if line.startswith("#define __MR_HT_"))
                    for macro, value in {
                        "_address_cells": "1",
                        "_3_byte_": "{0x00, 0xff, 0xfa}",
                        "cells_E_0_I_0": "0x8",
                        "cells_E_0_I_1": "0xff",
                        "cells_E_0_I_2": "0x42",
                        "cells_E_0_I_3": "0x0",
                        "wide": "0x10000000000ULL",
                        "cell_expression": "0x10",
                        "board_constant": "(BOARD_FLAGS | 1)",
                        "mixed_E_0_I_1": "9",
                        "mixed_E_1_I_0": '"string"',
                        "mixed_E_2_I_0": "{0xfe}",
                        "mixed_E_3_I_0": "0x1234",
                        "payload": "{0x22, 0x33}",
                        "escaped": r'"\377é"',
                    }.items():
                        self.assertEqual(definitions[f"__MR_HT_N_P_{macro}"], value)
                    self.assertIn("truncated", result.diagnostics.format_all())

    def test_omission_and_deletions_follow_the_merged_tree(self) -> None:
        source = """
        /dts-v1/;
        / {
            /omit-if-no-ref/ unused: stale {};
            /omit-if-no-ref/ keep: bus { 1wire@1.2 {}; };
            mark: removable {};
            replacing { old; };
            removed { old; };
            /delete-node/ removed;
            obsolete;
            deleted_prop: /delete-property/ obsolete;
        };
        /omit-if-no-ref/ &mark;
        / {
            /delete-node/ replacing;
            replacing { new; };
            target = <&{keep/1wire@1.2}>;
        };
        new_label: &keep { vendor,prop = <0x10>; };
        """
        with tempfile.TemporaryDirectory() as tmp:
            entry = Path(tmp) / "board.dts"
            entry.write_text(source, encoding="utf-8")
            result = HTCCompiler().compile(CompileOptions(
                entry, entry.with_suffix(".h"), use_cpp=False))
            self.assertTrue(result.ok, result.diagnostics.format_all())
            tree = result.tree
            self.assertEqual(set(tree.nodes_by_path),
                             {"/", "/bus", "/bus/1wire@1.2", "/replacing"})
            self.assertEqual(tree.labels, {"keep": "/bus", "new_label": "/bus"})
            self.assertEqual([p.name for p in tree.nodes_by_path["/replacing"].properties],
                             ["new"])
            self.assertEqual([p.name for p in tree.nodes_by_path["/"].properties],
                             ["target"])

    def test_pruning_overlapping_subtrees_preserves_sibling_order(self) -> None:
        source = """
        / {
            target = &keep;
            first {};
            /omit-if-no-ref/ old: unused {
                /omit-if-no-ref/ nested: optional {};
                leaf: child {};
            };
            /omit-if-no-ref/ bus {
                /omit-if-no-ref/ drop: unused {};
                keep: device {};
            };
            last {};
        };
        """
        diagnostics = Diagnostics()
        tokens = Lexer(source, "<test>", diagnostics).tokenize()
        tree = SemanticBuilder(diagnostics).build(Parser(tokens, diagnostics).parse())
        self.assertFalse(diagnostics.has_errors(), diagnostics.format_all())
        self.assertEqual(list(tree.nodes_by_path),
                         ["/", "/first", "/bus", "/bus/device", "/last"])
        self.assertEqual(tree.nodes_by_path["/"].children, ["/first", "/bus", "/last"])
        self.assertEqual(tree.nodes_by_path["/bus"].children, ["/bus/device"])
        self.assertEqual(tree.labels, {"keep": "/bus/device"})

    def test_invalid_binary_range_and_non_32_bit_reference_are_errors(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            entry = Path(tmp) / "board.dts"
            (entry.parent / "data.bin").write_bytes(b"\x00")
            for value, message in (
                ('/incbin/("data.bin", 0, 2)', "range exceeds the file size"),
                ("/bits/ 16 <&node>", "node references require 32-bit cells"),
            ):
                with self.subTest(value=value):
                    entry.write_text(f"/ {{ prop = {value}; node: test {{}}; }};",
                                     encoding="utf-8")
                    result = HTCCompiler().compile(CompileOptions(
                        entry, entry.with_suffix(".h"), use_cpp=False))
                    self.assertFalse(result.ok)
                    self.assertIn(message, result.diagnostics.format_all())

    def test_generated_macro_collisions_are_reported_before_output(self) -> None:
        cases = (
            ('dev { NAME = "bad"; };', "__MR_HT_N_S_dev_P_NAME"),
            ("values = <1 2>; values-LEN = <5>;", "__MR_HT_N_P_values_LEN"),
            ("values = <1 2>; values-E-0-I-1;", "__MR_HT_N_P_values_E_0_I_1"),
        )
        with tempfile.TemporaryDirectory() as tmp:
            entry = Path(tmp) / "board.dts"
            for body, macro in cases:
                with self.subTest(macro=macro):
                    entry.write_text(f"/ {{ {body} }};\n", encoding="utf-8")
                    result = HTCCompiler().compile(CompileOptions(
                        entry, entry.with_suffix(".h"), use_cpp=False))
                    self.assertFalse(result.ok)
                    self.assertIsNone(result.header_text)
                    self.assertIn(f"generated macro '{macro}' collides",
                                  result.diagnostics.format_all())

    def test_optional_node_pruning_does_not_hide_ambiguous_references(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            entry = Path(tmp) / "board.dts"
            for optional in ("", "/omit-if-no-ref/ "):
                with self.subTest(optional=optional):
                    entry.write_text(f"""
                    / {{
                        target = <&leaf>;
                        a {{ {optional}leaf {{}}; }};
                        b {{ {optional}leaf {{}}; }};
                    }};
                    """, encoding="utf-8")
                    result = HTCCompiler().compile(CompileOptions(
                        entry, entry.with_suffix(".h"), use_cpp=False))
                    self.assertFalse(result.ok)
                    self.assertIn("ambiguous reference: &leaf matches nodes /a/leaf, /b/leaf",
                                  result.diagnostics.format_all())

    def test_nested_native_includes_share_the_preprocessor_environment(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            entry = root / "board.dts"
            nested = root / "nested"
            nested.mkdir()
            entry.write_text("""
            /dts-v1/;
            #define BOARD_VALUE 7
            #include "nested/common.dtsi"
            / { /include/ "nested/inline.dtsi" after = <CHILD_VALUE>; };
            """, encoding="utf-8")
            (nested / "common.dtsi").write_text("""
            /* /include/ "not-a-file.dtsi" */
            #if 0
            /include/ "inactive.dtsi"
            #endif
            /include/
                "values.dtsi"
            """, encoding="utf-8")
            (nested / "values.dtsi").write_text("""
            #define CHILD_VALUE 9
            / { from-board = <BOARD_VALUE>; };
            """, encoding="utf-8")
            (nested / "inline.dtsi").write_text("""
            #if CHILD_VALUE == 9
                inline-value = <BOARD_VALUE>;
            #endif
            """, encoding="utf-8")
            for use_cpp in ((False, True) if any(shutil.which(tool) for tool in
                                                ("gcc", "clang", "cpp")) else (False,)):
                with self.subTest(use_cpp=use_cpp):
                    result = HTCCompiler().compile(CompileOptions(
                        entry, entry.with_suffix(".h"), use_cpp=use_cpp))
                    self.assertTrue(result.ok, result.diagnostics.format_all())
                    self.assertRegex(result.header_text, r"_P_from_board\s+7\b")
                    self.assertRegex(result.header_text, r"_P_inline_value\s+7\b")
                    self.assertRegex(result.header_text, r"_P_after\s+9\b")

    def test_strict_mode_warns_on_legacy_inline_arrays_only(self) -> None:
        source = "/ { legacy = [1, 2]; bytes = [00 ff]; };"
        for strict in (False, True):
            with self.subTest(strict=strict):
                diagnostics = Diagnostics()
                Parser(Lexer(source, "<test>", diagnostics).tokenize(),
                       diagnostics, strict=strict).parse()
                self.assertFalse(diagnostics.has_errors())
                self.assertEqual(len(diagnostics.diagnostics), int(strict))
                if strict:
                    self.assertIn("bracketed inline arrays", diagnostics.format_all())

    def test_override_duplicate_property_reported(self) -> None:
        source = (
            "/ {\n"
            "    uart0: uart0 {\n"
            "        baud = 115200;\n"
            "    };\n"
            "};\n"
            "&uart0 {\n"
            "    baud = 9600;\n"
            "    baud = 19200;\n"
            "};\n"
        )
        diagnostics = Diagnostics()
        tokens = Lexer(source, "<test>", diagnostics).tokenize()
        doc = Parser(tokens, diagnostics).parse()
        SemanticBuilder(diagnostics).build(doc)
        self.assertTrue(diagnostics.has_errors())

    def test_fixture_driver_hts_compiles(self) -> None:
        fixture = Path(__file__).resolve().parents[2] / "test" / "drivers" / "fixtures" / "driver.hts"
        if not fixture.is_file():
            self.skipTest("driver.hts fixture not found")
        with tempfile.TemporaryDirectory() as tmp:
            result = HTCCompiler().compile(CompileOptions(
                input_path=fixture,
                output_path=Path(tmp) / "driver.h",
                use_cpp=False,
            ))
            self.assertFalse(result.diagnostics.has_errors(),
                             result.diagnostics.format_all())


    def _compile_source(self, source: str):
        with tempfile.TemporaryDirectory() as tmp:
            entry = Path(tmp) / "board.hts"
            entry.write_text(source, encoding="utf-8")
            return HTCCompiler().compile(CompileOptions(
                input_path=entry,
                output_path=entry.with_suffix(".h"),
                use_cpp=False,
            ))

    def test_empty_path_reference_rejected_and_root_preserved(self) -> None:
        from plugins.htc.common.diagnostics import ErrorCode

        bad_prop = self._compile_source("/dts-v1/; / { p = &{}; };\n")
        self.assertFalse(bad_prop.ok)
        self.assertIsNone(bad_prop.header_text)
        self.assertTrue(
            any(d.code == ErrorCode.EXPECTED_IDENTIFIER
                and "expected path or label inside '&{...}'" in d.message
                for d in bad_prop.diagnostics.diagnostics),
            bad_prop.diagnostics.format_all(),
        )

        bad_override = self._compile_source(
            "/dts-v1/; / {}; &{} { a = <1>; };\n")
        self.assertFalse(bad_override.ok)
        self.assertIn("expected path or label inside '&{...}'",
                      bad_override.diagnostics.format_all())

        root_ref = self._compile_source("/dts-v1/; / { p = &{/}; };\n")
        self.assertTrue(root_ref.ok, root_ref.diagnostics.format_all())
        assert root_ref.header_text is not None
        definitions = dict(line.split(maxsplit=2)[1:]
                           for line in root_ref.header_text.splitlines()
                           if line.startswith("#define __MR_HT_"))
        self.assertEqual(definitions["__MR_HT_N_P_p"], "__MR_HT_N")

    def test_nested_expanded_array_depth_limit_and_single_group(self) -> None:
        from plugins.htc.common.diagnostics import ErrorCode

        for source in (
            "/dts-v1/; / { p = <<<1 2>>>; };\n",
            "/dts-v1/; / { p = <<1 2>>, <3 4>; };\n",
        ):
            with self.subTest(source=source):
                res = self._compile_source(source)
                self.assertFalse(res.ok)
                self.assertIsNone(res.header_text)
                self.assertTrue(
                    any(d.code == ErrorCode.INVALID_ARRAY
                        and "deeper than 2 levels" in d.message
                        for d in res.diagnostics.diagnostics),
                    res.diagnostics.format_all(),
                )

        two_level = self._compile_source("/dts-v1/; / { p = <<1 2>>; };\n")
        self.assertTrue(two_level.ok, two_level.diagnostics.format_all())
        assert two_level.header_text is not None
        definitions = dict(line.split(maxsplit=2)[1:]
                           for line in two_level.header_text.splitlines()
                           if line.startswith("#define __MR_HT_"))
        self.assertEqual(definitions["__MR_HT_N_P_p_E_0_I_0"], "1")
        self.assertEqual(definitions["__MR_HT_N_P_p_E_0_I_1"], "2")
        self.assertEqual(definitions["__MR_HT_N_P_p_E_NUM"], "1")
        self.assertEqual(definitions["__MR_HT_N_P_p_LEN"], "1")
        self.assertNotIn("__MR_HT_N_P_p", definitions)

        with_inline = self._compile_source(
            "/dts-v1/; / { p = <<[1, 2]> <[3, 4]>>; };\n")
        self.assertTrue(with_inline.ok, with_inline.diagnostics.format_all())
        assert with_inline.header_text is not None
        inline_defs = dict(line.split(maxsplit=2)[1:]
                           for line in with_inline.header_text.splitlines()
                           if line.startswith("#define __MR_HT_"))
        self.assertEqual(inline_defs["__MR_HT_N_P_p_E_0_I_0"], "{1, 2}")
        self.assertEqual(inline_defs["__MR_HT_N_P_p_E_1_I_0"], "{3, 4}")


class HTCBindingTests(unittest.TestCase):
    """Tests for schema-driven `*.binding.toml` validation in HTC."""

    def _compile(
        self,
        hts_source: str,
        bindings: dict[str, str],
        *,
        require_binding: bool = False,
        strict_bindings: bool = False,
    ):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            bdir = root / "bindings"
            bdir.mkdir()
            for rel_name, content in bindings.items():
                path = bdir / rel_name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(content, encoding="utf-8")
            hts = root / "board.hts"
            hts.write_text(hts_source, encoding="utf-8")
            return HTCCompiler().compile(CompileOptions(
                input_path=hts,
                output_path=root / "mr_hardgen.h",
                use_cpp=False,
                binding_dirs=(bdir,),
                require_binding=require_binding,
                strict_bindings=strict_bindings,
            ))

    @staticmethod
    def _load_repo_bindings(paths: tuple[str, ...]) -> dict[str, str]:
        """Read repository bindings while preserving their relative paths."""
        repo = Path(__file__).resolve().parents[2]
        return {
            path: (repo / path).read_text(encoding="utf-8")
            for path in paths
        }

    def test_binding_required_types_enum_range_and_disabled_skip(self) -> None:
        binding = """
compatible = "demo,sensor"

[properties.enabled-flag]
type = "bool"

[properties.addr]
type = "int"
required = true
enum = [0x48, 0x49]

[properties.gain]
type = "int"
min = 1
max = 8

[properties.scale]
type = "float"
min = 0.5
max = 2.0

[properties.mode]
type = "string"
enum = ["single", "continuous"]

[properties.reg-sym]
type = "ident"

[properties.mac]
type = "bytes"
length = 6

[properties.rates]
type = "int-array"
min-items = 1
max-items = 3
min = 0
max = 100
"""
        ok_hts = """
/dts-v1/;
/ {
    s0: sensor@48 {
        compatible = "demo,sensor";
        enabled-flag;
        addr = <0x48>;
        gain = <(1 << 2)>;
        scale = 1.5;
        mode = "single";
        reg-sym = REG_CTRL0;
        mac = [02 00 00 00 00 01];
        rates = <10 20>, <30>;
        user-custom-tag = "kept-silently";
    };
    s1: sensor@49 {
        compatible = "demo,sensor";
        status = "disabled";
    };
};
"""
        res = self._compile(ok_hts, {"sensor.binding.toml": binding})
        self.assertTrue(res.ok, res.diagnostics.format_all())
        self.assertEqual(res.diagnostics.diagnostics, [])

        bad_hts = """
/dts-v1/;
/ {
    s0: sensor@50 {
        compatible = "demo,sensor";
        enabled-flag = <1>;
        addr = <0x50>;
        gain = <16>;
        mode = "burst";
        mac = [01 02 03];
        rates = <10 20 30 40>;
    };
    s1: sensor@51 {
        compatible = "demo,sensor";
    };
};
"""
        res_bad = self._compile(bad_hts, {"sensor.binding.toml": binding})
        self.assertFalse(res_bad.ok)
        text = res_bad.diagnostics.format_all()
        self.assertIn("expects a boolean flag", text)
        self.assertIn("not in allowed enum", text)
        self.assertIn("exceeds maximum 8", text)
        self.assertIn("expects exactly 6 byte(s)", text)
        self.assertIn("expects at most 3 item(s)", text)
        self.assertIn("missing required property 'addr'", text)

    def test_binding_include_override_and_cycle_detection(self) -> None:
        base = """
name = "demo,base"

[properties.clken]
type = "ident"
required = true

[properties.irqn]
type = "ident"
"""
        child = """
compatible = "demo,uart"
include = ["demo,base"]

[properties.irqn]
required = true
"""
        hts = """
/dts-v1/;
/ {
    uart0 {
        compatible = "demo,uart";
        clken = clk_uart0;
    };
};
"""
        res = self._compile(
            hts, {"base.binding.toml": base, "uart.binding.toml": child})
        self.assertFalse(res.ok)
        self.assertIn("missing required property 'irqn'",
                      res.diagnostics.format_all())

        cyc_a = 'name = "a"\ninclude = ["b"]\n'
        cyc_b = 'name = "b"\ninclude = ["a"]\n'
        res_cyc = self._compile(
            "/dts-v1/; / {};",
            {"a.binding.toml": cyc_a, "b.binding.toml": cyc_b},
        )
        self.assertFalse(res_cyc.ok)
        self.assertIn("circular binding include",
                      res_cyc.diagnostics.format_all())

    def test_recompile_reloads_inherited_binding_with_overlapping_paths(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            subdir = root / "bindings"
            subdir.mkdir()
            entry = root / "board.hts"
            entry.write_text('/ { dev { compatible = "demo,dev"; addr = <5>; }; };',
                             encoding="utf-8")
            base = subdir / "base.binding.toml"
            child = subdir / "device.binding.toml"
            child.write_text('compatible = "demo,dev"\ninclude = "base.binding.toml"',
                             encoding="utf-8")
            options = CompileOptions(entry, root / "out.h", use_cpp=False,
                                     binding_dirs=(root, subdir, child),
                                     require_binding=True)
            compiler = HTCCompiler()
            for limit in (6, 4, 6):
                base.write_text('name = "base"\n[properties.addr]\ntype = "int"\n'
                                f'max = {limit}\n', encoding="utf-8")
                result = compiler.compile(options)
                if limit == 4:
                    self.assertFalse(result.ok)
                    self.assertIn("exceeds maximum 4", result.diagnostics.format_all())
                else:
                    self.assertTrue(result.ok, result.diagnostics.format_all())

    def test_binding_tuples_target_bus_and_cross_constraints(self) -> None:
        gpio = """
compatible = "demo,gpio"
bus = "gpio"
"""
        i2c = """
compatible = "demo,i2c"
bus = "i2c"
"""
        dev = """
compatible = "demo,dev"
one-of = [["reg-a", "reg-b"]]
any-of = [["tx", "rx"]]

[properties.reg-a]
type = "ident"

[properties.reg-b]
type = "ident"

[properties.tx]
type = "tuple"
elements = [
    { type = "ref", target-bus = "gpio" },
    { type = "int", min = 0, max = 15 },
]

[properties.rx]
type = "tuple"
elements = [
    { type = "ref", target-bus = "gpio" },
    { type = "int", min = 0, max = 15 },
]

[properties.routes]
type = "tuple-array"
min-items = 1
elements = [
    { type = ["int", "ident"] },
    { type = "int", optional = true },
]

[properties.irqn]
type = "ident"
requires = ["irq-handler"]

[properties.irq-handler]
type = "ident"
requires = ["irqn"]

[pattern-properties."^ch-[0-3]$"]
type = "int"
min = 0
max = 7
"""
        ok_hts = """
/dts-v1/;
/ {
    gpio0: gpio0 { compatible = "demo,gpio"; };
    dev0 {
        compatible = "demo,dev";
        reg-a = DEV0;
        tx = <&gpio0 3>;
        routes = <0>, <REQ_A 1>;
        irqn = DEV0_IRQn;
        irq-handler = DEV0_IRQHandler;
        ch-2 = <5>;
    };
};
"""
        bindings = {
            "gpio.binding.toml": gpio,
            "i2c.binding.toml": i2c,
            "dev.binding.toml": dev,
        }
        res_ok = self._compile(ok_hts, bindings)
        self.assertTrue(res_ok.ok, res_ok.diagnostics.format_all())

        bad_hts = """
/dts-v1/;
/ {
    i2c0: i2c0 { compatible = "demo,i2c"; };
    dev0 {
        compatible = "demo,dev";
        reg-a = DEV0;
        reg-b = DEV1;
        tx = <&i2c0 20>;
        irqn = DEV0_IRQn;
        ch-2 = <9>;
    };
};
"""
        res_bad = self._compile(bad_hts, bindings)
        self.assertFalse(res_bad.ok)
        text = res_bad.diagnostics.format_all()
        self.assertIn("mutually exclusive", text)
        self.assertIn("expected target bus 'gpio'", text)
        self.assertIn("exceeds maximum 15", text)
        self.assertIn("requires property 'irq-handler'", text)
        self.assertIn("exceeds maximum 7", text)

    def test_binding_on_bus_and_child_binding(self) -> None:
        i2c_bus = """
compatible = "demo,i2c"
bus = "i2c"

[child-binding.properties.reg]
type = "int"
required = true
min = 0
max = 0x7f
"""
        sensor_on_i2c = """
compatible = "demo,bme"
on-bus = "i2c"

[properties.oversample]
type = "int"
required = true
"""
        ok_hts = """
/dts-v1/;
/ {
    i2c0 {
        compatible = "demo,i2c";
        bme@76 {
            compatible = "demo,bme";
            reg = <0x76>;
            oversample = <4>;
        };
    };
};
"""
        bindings = {
            "i2c.binding.toml": i2c_bus,
            "bme.binding.toml": sensor_on_i2c,
        }
        res_ok = self._compile(ok_hts, bindings)
        self.assertTrue(res_ok.ok, res_ok.diagnostics.format_all())

        # Missing child-binding required `reg` and wrong parent bus
        bad_hts = """
/dts-v1/;
/ {
    i2c0 {
        compatible = "demo,i2c";
        bme@76 {
            compatible = "demo,bme";
            oversample = <4>;
        };
    };
    orphan {
        compatible = "demo,bme";
        oversample = <4>;
    };
};
"""
        res_bad = self._compile(bad_hts, bindings)
        self.assertFalse(res_bad.ok)
        text = res_bad.diagnostics.format_all()
        self.assertIn("missing required property 'reg'", text)
        self.assertIn("must be a child of a bus node providing 'i2c'", text)

    def test_require_binding_with_child_binding(self) -> None:
        bus_binding = """
compatible = "demo,bus"

[child-binding.properties.reg]
type = "int"
required = true
"""
        bindings = {
            "bus.binding.toml": bus_binding,
            "device.binding.toml": 'compatible = "demo,device"\n',
        }
        for props, required, ok in (
            ('compatible = "demo,unknown"; reg = <1>;', True, False),
            ('compatible = "demo,unknown"; reg = <1>;', False, True),
            ('compatible = "demo,device"; reg = <1>;', True, True),
            ('reg = <1>;', True, True),
            ('compatible = "demo,unknown"; status = "disabled";', True, True),
            ('compatible = "demo,device";', True, False),
        ):
            with self.subTest(props=props, required=required):
                hts = f"""
/dts-v1/;
/ {{
    bus {{
        compatible = "demo,bus";
        child@1 {{
            {props}
        }};
    }};
}};
"""
                result = self._compile(
                    hts, bindings, require_binding=required)
                self.assertEqual(result.ok, ok,
                                 result.diagnostics.format_all())
                if not ok:
                    expected = ("no binding found" if "unknown" in props
                                else "missing required property 'reg'")
                    self.assertIn(expected, result.diagnostics.format_all())

    def test_pca9685_binding_matches_driver_limits(self) -> None:
        bindings = self._load_repo_bindings((
            "drivers/pwm/pwm_pca9685.binding.toml",
            "drivers/pwm/pwm-controller.binding.toml",
            "arch/win/platform/drivers/i2c/i2c.binding.toml",
        ))
        for addr, oscillator, ok in (
            (0x3f, None, False), (0x40, None, True), (0x6f, None, True),
            (0x70, None, False), (0x71, None, True), (0x77, None, True),
            (0x78, None, False), (0x7f, None, False),
            (0x40, 999999, False), (0x40, 1000000, True),
            (0x40, 50000000, True), (0x40, 50000001, False),
        ):
            with self.subTest(addr=addr, oscillator=oscillator):
                extra = (f"oscillator-hz = <{oscillator}>;"
                         if oscillator is not None else "")
                hts = f"""
/dts-v1/;
/ {{
    i2c0: i2c0 {{
        compatible = "win,i2c";
    }};
    pwm0 {{
        compatible = "pwm,pca9685";
        i2c = <&i2c0>;
        addr = <{addr}>;
        {extra}
    }};
}};
"""
                result = self._compile(
                    hts, bindings, require_binding=True, strict_bindings=True)
                self.assertEqual(result.ok, ok,
                                 result.diagnostics.format_all())

    def test_strict_standard_controller_properties(self) -> None:
        bindings = self._load_repo_bindings((
            "drivers/gpio/gpio-controller.binding.toml",
            "arch/win/platform/drivers/gpio/gpio.binding.toml",
            "drivers/pwm/pwm-controller.binding.toml",
            "drivers/dma/dma-controller.binding.toml",
            "drivers/interrupt-controller.binding.toml",
        ))
        for role in ("pwm", "dma", "interrupt"):
            bindings[f"{role}.binding.toml"] = (
                f'compatible = "demo,{role}"\n'
                f'include = ["mrx,{role}-controller"]\n')
        bindings["plain.binding.toml"] = 'compatible = "demo,plain"\n'
        for compatible, props, ok in (
            ("win,gpio", "gpio-controller; #gpio-cells = <2>;", True),
            ("win,gpio", "gpio-controller = <1>;", False),
            ("win,gpio", '#gpio-cells = "two";', False),
            ("win,gpio", "gpio-controllerr;", False),
            ("demo,plain", "gpio-controller;", False),
            ("demo,plain", 'model = "demo"; dma-ranges;', True),
            ("demo,pwm", "channel-mask = <1>; #pwm-cells = <3>;", True),
            ("demo,dma", "#dma-cells = <1>;", True),
            ("demo,interrupt",
             "interrupt-controller; #interrupt-cells = <2>;", True),
        ):
            with self.subTest(compatible=compatible, props=props):
                hts = f"""
/dts-v1/;
/ {{
    node {{
        compatible = "{compatible}";
        {props}
    }};
}};
"""
                result = self._compile(hts, bindings, strict_bindings=True)
                self.assertEqual(result.ok, ok,
                                 result.diagnostics.format_all())

    def test_mcp23x17_binding_bus_specific_address(self) -> None:
        bindings = self._load_repo_bindings((
            "drivers/gpio/gpio_mcp23x17.binding.toml",
            "drivers/gpio/gpio-controller.binding.toml",
            "arch/win/platform/drivers/i2c/i2c.binding.toml",
            "arch/win/platform/drivers/spi/spi.binding.toml",
        ))
        for bus, addresses in (
            ("spi = <&spi0 0>;", ((0, True), (7, True), (8, False),
                                  (0x20, False), (0x27, False))),
            ("i2c = <&i2c0>;", ((0, False), (7, False), (0x1f, False),
                                (0x20, True), (0x27, True), (0x28, False))),
            ("", ((0, False),)),
            ("i2c = <&i2c0>; spi = <&spi0 0>;", ((0, False),)),
        ):
            for addr, ok in addresses:
                with self.subTest(bus=bus, addr=addr):
                    hts = f"""
/dts-v1/;
/ {{
    i2c0: i2c0 {{
        compatible = "win,i2c";
    }};
    spi0: spi0 {{
        compatible = "win,spi";
    }};
    exp0 {{
        compatible = "gpio,mcp23x17";
        {bus}
        addr = <{addr}>;
    }};
}};
"""
                    result = self._compile(
                        hts, bindings, require_binding=True,
                        strict_bindings=True)
                    self.assertEqual(result.ok, ok,
                                     result.diagnostics.format_all())

        missing_addr_hts = """
/dts-v1/;
/ {
    spi0: spi0 {
        compatible = "win,spi";
    };
    exp0 {
        compatible = "gpio,mcp23x17";
        spi = <&spi0 0>;
    };
};
"""
        result = self._compile(missing_addr_hts, bindings)
        self.assertFalse(result.ok)
        self.assertIn("missing required property 'addr'",
                      result.diagnostics.format_all())

    def test_binding_conditional_ranges(self) -> None:
        base = """
name = "demo,base"

[properties.mode-a]
type = "bool"

[properties.mode-b]
type = "bool"

[properties.value]
type = "int"
min = 2
range-when = { mode-a = { max = 5 }, mode-b = { min = 4 } }
"""
        child = """
compatible = "demo,child"
include = ["demo,base"]

[properties.value]
required = true
"""
        bindings = {"base.binding.toml": base, "child.binding.toml": child}
        for flags, value, ok in (
            ("", 1, False), ("", 10, True), ("mode_a;", 5, True),
            ("mode-a;", 6, False), ("mode-a;", 1, False),
            ("mode-b;", 3, False), ("mode-a; mode-b;", 4, True),
            ("mode-a; mode-b;", 6, False),
        ):
            with self.subTest(flags=flags, value=value):
                hts = f"""
/dts-v1/;
/ {{
    n {{
        compatible = "demo,child";
        {flags}
        value = <{value}>;
    }};
}};
"""
                result = self._compile(hts, bindings, strict_bindings=True)
                self.assertEqual(result.ok, ok,
                                 result.diagnostics.format_all())

        for rule in (
            '{}', '[]', '{ mode-a = {} }',
            '{ mode-a = { min = 9, max = 2 } }',
            '{ mode-a = { max = true } }',
            '{ mode-a = { mix = 2 } }',
            '{ typo = { max = 2 } }',
            '{ mode-a = { max = 5 }, mode_a = { min = 2 } }',
        ):
            with self.subTest(rule=rule):
                invalid = base.replace(
                    '{ mode-a = { max = 5 }, mode-b = { min = 4 } }', rule)
                result = self._compile('/dts-v1/; / {};', {
                    "base.binding.toml": invalid})
                self.assertFalse(result.ok, result.diagnostics.format_all())

        invalid = base.replace('type = "int"', 'type = "string"')
        result = self._compile('/dts-v1/; / {};', {
            "base.binding.toml": invalid})
        self.assertFalse(result.ok)

    def test_binding_typo_warning_strict_and_underscore_normalization(self) -> None:
        binding = """
compatible = "demo,chip"

[properties.cascade-num]
type = "int"
min = 1
max = 4
"""
        # Underscore form matches hyphenated binding cleanly
        norm_hts = """
/dts-v1/;
/ {
    c0 {
        compatible = "demo,chip";
        cascade_num = <2>;
        my-extra-flag = "custom";
    };
};
"""
        res_norm = self._compile(norm_hts, {"chip.binding.toml": binding})
        self.assertTrue(res_norm.ok, res_norm.diagnostics.format_all())
        self.assertEqual(res_norm.diagnostics.diagnostics, [])

        # Typo produces a warning without blocking normal build
        typo_hts = """
/dts-v1/;
/ {
    c0 {
        compatible = "demo,chip";
        cascade-nums = <2>;
    };
};
"""
        res_typo = self._compile(typo_hts, {"chip.binding.toml": binding})
        self.assertTrue(res_typo.ok, res_typo.diagnostics.format_all())
        self.assertIn("did you mean 'cascade-num'?",
                      res_typo.diagnostics.format_all())

        # Strict mode rejects unknown properties; require-binding rejects missing binding
        res_strict = self._compile(
            norm_hts, {"chip.binding.toml": binding}, strict_bindings=True)
        self.assertFalse(res_strict.ok)
        self.assertIn("unknown property 'my-extra-flag'",
                      res_strict.diagnostics.format_all())

        res_req = self._compile(
            '/dts-v1/; / { x { compatible = "demo,unknown"; }; };',
            {"chip.binding.toml": binding},
            require_binding=True,
        )
        self.assertFalse(res_req.ok)
        self.assertIn("no binding found", res_req.diagnostics.format_all())

    def test_cli_default_and_external_bindings_on_all_platform_boards(self) -> None:
        repo_root = Path(__file__).resolve().parents[2]
        boards = [
            repo_root / "ci" / "platforms" / "stm32" / "f103.hts",
            repo_root / "ci" / "platforms" / "stm32" / "f407.hts",
            repo_root / "ci" / "platforms" / "stm32" / "h563.hts",
            repo_root / "ci" / "platforms" / "stm32" / "h743.hts",
            repo_root / "ci" / "platforms" / "ch32" / "ch32v003.hts",
            repo_root / "ci" / "platforms" / "ch32" / "ch32v203.hts",
            repo_root / "ci" / "platforms" / "ch32" / "ch32v307.hts",
            repo_root / "ci" / "platforms" / "zynq7000" / "zed.hts",
        ]
        with tempfile.TemporaryDirectory() as tmp:
            out_path = Path(tmp) / "mr_hardgen.h"
            for hts_path in boards:
                if not hts_path.is_file():
                    continue
                completed = subprocess.run(
                    [
                        sys.executable,
                        str(repo_root / "scripts"),
                        "htc",
                        "-i",
                        str(hts_path),
                        "-o",
                        str(out_path),
                        "--no-cpp",
                        "--require-binding",
                        "--strict-bindings",
                    ],
                    cwd=repo_root,
                    capture_output=True,
                    text=True,
                    check=False,
                )
                self.assertEqual(
                    completed.returncode, 0,
                    f"{hts_path.name} failed:\n{completed.stdout}\n"
                    f"{completed.stderr}")

    def test_all_in_tree_drivers_have_valid_bindings(self) -> None:
        import re
        from plugins.htc.backend.names import MacroNames
        from plugins.htc.validation import BindingRegistry

        repo_root = Path(__file__).resolve().parents[2]
        diagnostics = Diagnostics()
        registry = BindingRegistry(diagnostics)
        registry.load_directories([repo_root / "drivers", repo_root / "arch"])
        self.assertFalse(diagnostics.has_errors(), diagnostics.format_all())

        bound_norms = {
            MacroNames.normalize_identifier(compat)
            for compat, _ in registry._by_key
        }
        missing: list[str] = []
        for root_name in ("drivers", "arch"):
            for path in sorted((repo_root / root_name).rglob("*.c")):
                match = re.search(
                    r"#define\s+MR_HT_COMPAT\s+(\w+)",
                    path.read_text(encoding="utf-8", errors="ignore"),
                )
                if match and match.group(1) not in bound_norms:
                    missing.append(f"{path.relative_to(repo_root)}: {match.group(1)}")
        self.assertEqual(missing, [], f"Drivers missing bindings: {missing}")

    def test_binding_bytes_accepts_legacy_inline_byte_array(self) -> None:
        binding = """
compatible = "demo,net"

[properties.mac]
type = "bytes"
required = true
length = 6
"""
        ok_hts = """
/dts-v1/;
/ {
    net0 {
        compatible = "demo,net";
        mac = [0x02, 0x00, 0x00, 0x00, 0x00, 0x01];
    };
};
"""
        res_ok = self._compile(ok_hts, {"net.binding.toml": binding})
        self.assertTrue(res_ok.ok, res_ok.diagnostics.format_all())

        bad_hts = """
/dts-v1/;
/ {
    net0 {
        compatible = "demo,net";
        mac = [0x02, 0x1ff, 0x00, 0x00, 0x00, 0x01];
    };
};
"""
        res_bad = self._compile(bad_hts, {"net.binding.toml": binding})
        self.assertFalse(res_bad.ok)
        self.assertIn("must be in range 0..255",
                      res_bad.diagnostics.format_all())


if __name__ == "__main__":
    unittest.main()
