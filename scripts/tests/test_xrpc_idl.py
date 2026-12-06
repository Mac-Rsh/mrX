#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""Unit tests for the RPC IDL compiler plugin."""

from pathlib import Path
import sys
import tempfile
import unittest

SCRIPTS_DIR = Path(__file__).resolve().parents[1]
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

from plugins.htc.common.diagnostics import Diagnostics
from plugins.xrpc_idl.backend.symbols import CSymbolChecker
from plugins.xrpc_idl.compiler import CompileOptions, XrpcIdlCompiler
from plugins.xrpc_idl.frontend.lexer import Lexer
from plugins.xrpc_idl.frontend.parser import Parser
from plugins.xrpc_idl.frontend.syntax import StructDecl
from plugins.xrpc_idl.semantic.builder import SemanticBuilder


class XrpcIdlTests(unittest.TestCase):
    """Regression tests for RPC IDL parser, semantic, and symbol checking."""

    def test_unclosed_struct_does_not_swallow_next_struct(self) -> None:
        source = (
            "struct Broken {\n"
            "    x: u32;\n"
            "struct Valid {\n"
            "    y: u32;\n"
            "};\n"
        )
        diagnostics = Diagnostics()
        tokens = Lexer(source, "<test>", diagnostics).tokenize()
        doc = Parser(tokens, diagnostics).parse()
        self.assertTrue(diagnostics.has_errors())
        struct_names = [
            decl.name for decl in doc.declarations
            if isinstance(decl, StructDecl)
        ]
        self.assertEqual(struct_names, ["Valid"])

    def test_out_of_order_service_ids_do_not_collide(self) -> None:
        source = (
            "service A @1 { ping(); };\n"
            "service B @0 { pong(); };\n"
            "service C { echo(); };\n"
        )
        diagnostics = Diagnostics()
        tokens = Lexer(source, "<test>", diagnostics).tokenize()
        doc = Parser(tokens, diagnostics).parse()
        schema = SemanticBuilder(diagnostics).build(doc)
        self.assertFalse(diagnostics.has_errors(), diagnostics.format_all())
        self.assertEqual(schema.services["C"].service_id, 2)

    def test_self_desc_symbol_collision_detected(self) -> None:
        source = "service xrpc { decode_self_desc(); };\n"
        diagnostics = Diagnostics()
        tokens = Lexer(source, "<test>", diagnostics).tokenize()
        doc = Parser(tokens, diagnostics).parse()
        schema = SemanticBuilder(diagnostics).build(doc)
        CSymbolChecker(diagnostics).check(schema)
        self.assertTrue(diagnostics.has_errors())

    def test_fixture_xrpc_idl_compiles(self) -> None:
        fixture = Path(__file__).resolve().parents[2] / "test" / "modules" / "xrpc" / "xrpc.idl"
        if not fixture.is_file():
            self.skipTest("xrpc.idl fixture not found")
        result = XrpcIdlCompiler().compile(CompileOptions(
            input_path=fixture,
            use_cpp=False,
        ))
        self.assertFalse(result.diagnostics.has_errors(),
                         result.diagnostics.format_all())
        self.assertIn("#ifndef __MR_XRPC_IDL_H__", result.header_text)
        self.assertIn("#include <mrX/modules/xrpc/mr_xrpc.h>", result.source_text)

    def test_coalesced_fixed_slot_uses_byte_pointer_offset(self) -> None:
        source = (
            "service demo {\n"
            "    op(items: u8<4>, a: u16, b: u16) -> (ok: u8);\n"
            "};\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            idl_path = Path(tmp) / "demo.idl"
            idl_path.write_text(source, encoding="utf-8")
            result = XrpcIdlCompiler().compile(CompileOptions(
                input_path=idl_path,
                use_cpp=False,
            ))
            self.assertFalse(result.diagnostics.has_errors(),
                             result.diagnostics.format_all())
            assert result.source_text is not None
            self.assertIn("mr_memmove(p + ", result.source_text)
            self.assertNotIn("mr_memmove(&request->a", result.source_text)
            self.assertIn("MR_XRPC_CALL_PUBLIC", result.source_text)
            self.assertIn("session->request.payload", result.source_text)
            self.assertIn("session->response.payload", result.source_text)

    def test_visibility_qualifiers_and_self_desc_filtering(self) -> None:
        source = (
            "local service vm_sys @1 {\n"
            "    secret @0 (code: u32) -> (ok: u8);\n"
            "    public exposed @1 (x: u16) -> (y: u16);\n"
            "};\n"
            "service ext @2 {\n"
            "    local internal_only @0 () -> ();\n"
            "    remote host_only @1 (v: u8) -> (v: u8);\n"
            "    shared @2 () -> ();\n"
            "};\n"
            "local service hidden_only @3 {\n"
            "    ping @0 () -> ();\n"
            "};\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            idl_path = Path(tmp) / "vis.idl"
            idl_path.write_text(source, encoding="utf-8")
            result = XrpcIdlCompiler().compile(CompileOptions(
                input_path=idl_path,
                use_cpp=False,
            ))
            self.assertFalse(result.diagnostics.has_errors(),
                             result.diagnostics.format_all())
            assert result.source_text is not None
            assert result.schema is not None
            vm_sys = result.schema.services["vm_sys"]
            self.assertEqual(vm_sys.visibility, "local")
            self.assertEqual(vm_sys.methods[0].visibility, "local")
            self.assertEqual(vm_sys.methods[1].visibility, "public")
            ext = result.schema.services["ext"]
            self.assertEqual(ext.visibility, "public")
            self.assertEqual(ext.methods[0].visibility, "local")
            self.assertEqual(ext.methods[1].visibility, "remote")
            self.assertEqual(ext.methods[2].visibility, "public")

            self.assertIn("MR_XRPC_CALL_LOCAL", result.source_text)
            self.assertIn("MR_XRPC_CALL_REMOTE", result.source_text)
            self.assertIn("MR_XRPC_CALL_PUBLIC", result.source_text)

            # Verify MRID self-desc excludes local-only methods and services
            from plugins.xrpc_idl.backend.schema import SchemaEncoder
            import zlib
            blob = SchemaEncoder().encode(result.schema)
            self.assertEqual(blob[:4], b"MRID")
            raw = (zlib.decompress(blob[5:])
                   if (blob[4] & 0x0F) == 1 else blob[5:])
            self.assertIn(b"exposed", raw)
            self.assertIn(b"host_only", raw)
            self.assertIn(b"shared", raw)
            self.assertNotIn(b"secret", raw)
            self.assertNotIn(b"internal_only", raw)
            self.assertNotIn(b"hidden_only", raw)

    def test_big_endian_swap_codegen(self) -> None:
        source = (
            "enum Mode : u16 { OFF = 0, ON = 1 };\n"
            "struct Point { x: i32; y: f64; };\n"
            "service endian {\n"
            "    fixed_multi @0 (m: Mode, pt: Point, arr: u16[2]) -> (val: f32);\n"
            "    fixed_u8 @1 (a: u8, b: i8) -> (ok: u8);\n"
            "    var_multi @2 (nums: u32<4>) -> (vals: f64<2>);\n"
            "};\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            idl_path = Path(tmp) / "endian.idl"
            idl_path.write_text(source, encoding="utf-8")
            result = XrpcIdlCompiler().compile(CompileOptions(
                input_path=idl_path,
                use_cpp=False,
            ))
            self.assertFalse(result.diagnostics.has_errors(),
                             result.diagnostics.format_all())
            assert result.source_text is not None
            src = result.source_text
            # Self-desc offset conversion
            self.assertIn("offset = MR_XRPC_LE32(offset);", src)
            # Fixed helpers marked MR_UNUSED
            self.assertIn("static MR_UNUSED mr_err_t xrpc_decode_fixed_", src)
            self.assertIn("static MR_UNUSED mr_err_t xrpc_encode_fixed_", src)
            # Self-contained BE swap helpers emitted on demand
            self.assertIn("MR_INLINE void xrpc_swap16(void *ptr)", src)
            self.assertIn("MR_INLINE void xrpc_swap32(void *ptr)", src)
            self.assertIn("MR_INLINE void xrpc_swap64(void *ptr)", src)
            # Fixed multi-byte method: BE function + LE macro alias
            self.assertIn("#define xrpc_decode_endian_fixed_multi xrpc_decode_fixed_", src)
            self.assertIn("#define xrpc_encode_endian_fixed_multi xrpc_encode_fixed_", src)
            self.assertIn("xrpc_swap16(&request->m);", src)
            self.assertIn("xrpc_swap32(&request->pt.x);", src)
            self.assertIn("xrpc_swap64(&request->pt.y);", src)
            self.assertIn("xrpc_swap16(&request->arr[i]);", src)
            self.assertIn("xrpc_swap32(&response->val);", src)
            # Fixed 1-byte method: no per-method BE wrapper
            self.assertNotIn("xrpc_decode_endian_fixed_u8", src)
            self.assertNotIn("xrpc_encode_endian_fixed_u8", src)
            # Variable-array method: guarded BE swap loops
            self.assertIn("xrpc_swap32(&request->nums.data[i]);", src)
            self.assertIn("xrpc_swap64(&response->vals.data[i]);", src)


if __name__ == "__main__":
    unittest.main()
