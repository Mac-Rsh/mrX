#!/usr/bin/env python3
# -*- coding: utf-8 -*-

"""Unit tests for build preparation and project maintenance commands."""

from io import StringIO
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
from xml.etree.ElementTree import parse

SCRIPTS_DIR = Path(__file__).resolve().parents[1]
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

from framework.console import Console
from framework.context import CommandContext, SessionState
from framework.parser import CommandParser
from framework.registry import CommandRegistry
from framework.runner import CommandRunner
from plugins.kconfig.kconfig import KconfigCommand
from plugins.mdk.mdk import MDKCommand
from plugins.platform.platform import PlatformCommand
from plugins.sections.sections import SectionEntry, SectionsCommand


def _run_cmd(command, args: list[str], cwd: Path, *,
             environment: dict[str, str] | None = None,
             console: Console | None = None) -> int:
    """Execute one Command instance in an isolated context."""
    registry = CommandRegistry()
    node = registry.register(command)
    parser = CommandParser("test")
    outcome = parser.parse(node, args)
    if outcome.exit_code is not None:
        return outcome.exit_code
    assert outcome.arguments is not None
    context = CommandContext(
        project_root=cwd,
        session=SessionState(cwd=cwd),
        console=console if console is not None else Console(color=False),
        environment=environment if environment is not None else {},
    )
    return CommandRunner().run(node, context, outcome.arguments)


class ToolsTests(unittest.TestCase):
    """End-to-end tests for sections, platform, and mdk commands."""

    def test_kconfig_uses_project_sources_and_preserves_unchanged_header(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "Kconfig").write_text(
                'source "$(MRX_TEST_KCONFIG)"\n', encoding="utf-8")
            (root / "symbols").write_text(
                'config MESSAGE\n\tstring "Message"\n', encoding="utf-8")
            config = root / ".config"
            config.write_text('CONFIG_MESSAGE="#define CONFIG_literal"\n',
                              encoding="utf-8")
            header = root / "gen" / "mr_config.h"
            args = ["--no-ui", "-o", "gen/mr_config.h"]
            env = dict(os.environ, MRX_TEST_KCONFIG="symbols", srctree="",
                       CONFIG_="CONFIG_", KCONFIG_AUTOHEADER_HEADER="")
            self.assertEqual(_run_cmd(KconfigCommand(), args, root,
                                      environment=env), 0)
            self.assertIn('#define MESSAGE "#define CONFIG_literal"',
                          header.read_text(encoding="utf-8"))
            self.assertIn('CONFIG_MESSAGE=', config.read_text(encoding="utf-8"))
            os.utime(header, (1_700_000_000, 1_700_000_000))
            mtime = header.stat().st_mtime_ns
            self.assertEqual(_run_cmd(KconfigCommand(), args, root,
                                      environment=env), 0)
            self.assertEqual(header.stat().st_mtime_ns, mtime)

    def test_kconfig_defaults_creates_config_but_never_overwrites_one(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "Kconfig").write_text(
                'config ENABLED\n\tbool "Enabled"\n\tdefault y\n',
                encoding="utf-8")
            config = root / "board" / ".config"
            header = root / "gen" / "mr_config.h"
            args = ["--defaults", "-c", "board/.config", "-o", "gen/mr_config.h"]
            self.assertEqual(_run_cmd(KconfigCommand(), args, root), 0)
            self.assertIn("CONFIG_ENABLED=y", config.read_text(encoding="utf-8"))
            initial_header = header.read_bytes()
            self.assertIn(b"#define ENABLED 1", initial_header)

            config.write_text("# CONFIG_ENABLED is not set\n", encoding="utf-8")
            initial_config = config.read_bytes()
            self.assertNotEqual(_run_cmd(KconfigCommand(), args, root), 0)
            self.assertEqual(config.read_bytes(), initial_config)
            self.assertEqual(header.read_bytes(), initial_header)

    def test_kconfig_requires_applies_enable_min_and_preserves_higher_values(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            ver_dir = root / "include" / "mrX" / "kernel"
            ver_dir.mkdir(parents=True)
            (ver_dir / "mr_version.h").write_text(
                "#define MR_VERSION_MAJOR (1U)\n"
                "#define MR_VERSION_MINOR (2U)\n"
                "#define MR_VERSION_PATCH (0U)\n",
                encoding="utf-8")
            (root / "Kconfig").write_text(
                'config MR_USE_TRACE\n\tbool "Trace"\n\tdefault n\n'
                'config MR_USE_WORK_TRACE\n\tdepends on MR_USE_TRACE\n'
                '\tbool "Work trace"\n\tdefault n\n'
                'config MR_CFG_TRACE_ARGS_MAX\n\tdepends on MR_USE_TRACE\n'
                '\tint "Args max"\n\tdefault 4\n\trange 4 8\n'
                'config MR_CFG_CLOCK_HOOK_SIZE\n\tint "Hook size"\n'
                '\tdefault 2\n\trange 2 16\n',
                encoding="utf-8")
            (root / ".config").write_text(
                "# CONFIG_MR_USE_TRACE is not set\n"
                "CONFIG_MR_CFG_CLOCK_HOOK_SIZE=10\n",
                encoding="utf-8")
            (root / "mod_a.toml").write_text(
                'module = "xtrace"\n'
                'mrx_min_version = "1.0.0"\n'
                "[enable]\n"
                "MR_USE_WORK_TRACE = true\n"
                "MR_USE_TRACE = true\n"
                "[min]\n"
                "MR_CFG_TRACE_ARGS_MAX = 6\n"
                "MR_CFG_CLOCK_HOOK_SIZE = 4\n",
                encoding="utf-8")
            (root / "mod_b.toml").write_text(
                'module = "xprof"\n'
                "[min]\n"
                "MR_CFG_TRACE_ARGS_MAX = 7\n",
                encoding="utf-8")
            header = root / "gen" / "mr_config.h"
            args = [
                "--no-ui",
                "-r", "mod_a.toml",
                "-r", "mod_b.toml",
                "-o", "gen/mr_config.h",
            ]
            self.assertEqual(_run_cmd(KconfigCommand(), args, root), 0)
            text = header.read_text(encoding="utf-8")
            self.assertIn("#define MR_USE_TRACE 1", text)
            self.assertIn("#define MR_USE_WORK_TRACE 1", text)
            self.assertIn("#define MR_CFG_TRACE_ARGS_MAX 7", text)
            self.assertIn("#define MR_CFG_CLOCK_HOOK_SIZE 10", text)

    def test_kconfig_requires_rejects_conflicts_unsatisfiable_and_old_version(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            ver_dir = root / "include" / "mrX" / "kernel"
            ver_dir.mkdir(parents=True)
            (ver_dir / "mr_version.h").write_text(
                "#define MR_VERSION_MAJOR (1U)\n"
                "#define MR_VERSION_MINOR (0U)\n"
                "#define MR_VERSION_PATCH (0U)\n",
                encoding="utf-8")
            (root / "Kconfig").write_text(
                'config MR_USE_TRACE\n\tbool "Trace"\n\tdefault n\n'
                'config MR_CFG_TRACE_ARGS_MAX\n\tint "Args"\n'
                '\tdefault 4\n\trange 4 8\n',
                encoding="utf-8")
            (root / ".config").write_text(
                "# CONFIG_MR_USE_TRACE is not set\n"
                "CONFIG_MR_CFG_TRACE_ARGS_MAX=4\n",
                encoding="utf-8")
            (root / "req_on.toml").write_text(
                'module = "a"\n[enable]\nMR_USE_TRACE = true\n',
                encoding="utf-8")
            (root / "req_off.toml").write_text(
                'module = "b"\n[enable]\nMR_USE_TRACE = false\n',
                encoding="utf-8")
            (root / "req_range.toml").write_text(
                'module = "c"\n[min]\nMR_CFG_TRACE_ARGS_MAX = 16\n',
                encoding="utf-8")
            (root / "req_ver.toml").write_text(
                'module = "d"\nmrx_min_version = "2.0.0"\n',
                encoding="utf-8")
            (root / "req_unknown.toml").write_text(
                'module = "e"\n[enable]\nMR_USE_NO_SUCH_SYM = true\n',
                encoding="utf-8")

            for bad_args in (
                ["--no-ui", "-r", "req_on.toml", "-r", "req_off.toml", "-o", "out.h"],
                ["--no-ui", "-r", "req_range.toml", "-o", "out.h"],
                ["--no-ui", "-r", "req_ver.toml", "-o", "out.h"],
                ["--no-ui", "-r", "req_unknown.toml", "-o", "out.h"],
            ):
                stderr = StringIO()
                console = Console(stdout=StringIO(), stderr=stderr, color=False)
                self.assertNotEqual(
                    _run_cmd(KconfigCommand(), bad_args, root, console=console), 0
                )

    def test_kconfig_requires_interactive_prepares_and_validates_without_override(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "Kconfig").write_text(
                'config MR_USE_TRACE\n\tbool "Trace"\n\tdefault n\n',
                encoding="utf-8")
            config = root / ".config"
            config.write_text("# CONFIG_MR_USE_TRACE is not set\n", encoding="utf-8")
            (root / "req.toml").write_text(
                'module = "xtrace"\n[enable]\nMR_USE_TRACE = true\n',
                encoding="utf-8")
            header = root / "gen" / "mr_config.h"

            orig_run = subprocess.run
            observed: list[str] = []

            def fake_run(cmd, *args, **kwargs):
                if len(cmd) >= 3 and cmd[1] == "-m" and cmd[2] == "menuconfig":
                    observed.append(config.read_text(encoding="utf-8"))
                    # Simulate user turning MR_USE_TRACE off inside menuconfig.
                    config.write_text("# CONFIG_MR_USE_TRACE is not set\n",
                                      encoding="utf-8")
                    return subprocess.CompletedProcess(cmd, 0)
                return orig_run(cmd, *args, **kwargs)

            stderr = StringIO()
            console = Console(stdout=StringIO(), stderr=stderr, color=False)
            with patch("plugins.kconfig.kconfig.subprocess.run", side_effect=fake_run):
                rc = _run_cmd(
                    KconfigCommand(),
                    ["-r", "req.toml", "-o", "gen/mr_config.h"],
                    root,
                    console=console,
                )
            self.assertNotEqual(rc, 0)
            self.assertEqual(len(observed), 1)
            self.assertIn("CONFIG_MR_USE_TRACE=y", observed[0])
            self.assertFalse(header.exists())
            self.assertIn("xtrace", stderr.getvalue())

    def test_kconfig_rechecks_requirements_after_menu_without_rewriting_config(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "Kconfig").write_text(
                'config ENABLED\n\tbool "Enabled"\n', encoding="utf-8")
            config = root / ".config"
            config.write_text("CONFIG_ENABLED=y\n", encoding="utf-8")
            os.utime(config, (1_700_000_000, 1_700_000_000))
            mtime = config.stat().st_mtime_ns
            req = root / "req.toml"
            req.write_text("[enable]\nENABLED = true\n", encoding="utf-8")
            original_run = subprocess.run

            def menu_changes_requirements(cmd, **kwargs):
                if cmd[1:3] == ["-m", "menuconfig"]:
                    req.write_text('mrx_min_version = "2.0.0"\n', encoding="utf-8")
                    return subprocess.CompletedProcess(cmd, 0)
                return original_run(cmd, **kwargs)

            stderr = StringIO()
            with patch("plugins.kconfig.kconfig.subprocess.run",
                       side_effect=menu_changes_requirements):
                rc = _run_cmd(KconfigCommand(), ["-r", "req.toml", "-o", "out.h"],
                              root, console=Console(StringIO(), stderr))
            self.assertNotEqual(rc, 0)
            self.assertIn("Cannot verify mrx_min_version", stderr.getvalue())
            self.assertEqual(config.stat().st_mtime_ns, mtime)
            self.assertFalse((root / "out.h").exists())

    def test_sections_updates_multiple_blocks_in_source_order(self) -> None:
        source = (
            'SECTIONS {\n  ".a" : { *(.a) }\n'
            '  /* mrX sections begin: .old */\n  .old : { *(.obsolete) }\n'
            '  /* mrX sections end: .old */\n}\n'
            '/* .b : { } */\nSECTIONS {\n  .b (NOLOAD) : { *(.b) } > RAM\n}\n'
        )
        sections = [SectionEntry(name, f"{name}.*", f".{name}", True, False)
                    for name in ("b", "new", "old", "a")]
        update = SectionsCommand._update_linker_script
        text = update(source, sections)
        self.assertEqual(update(text, sections), text)
        self.assertNotIn(".obsolete", text)
        first, second = text.split("/* .b : { } */")
        self.assertIn('".a" : { *(.a)', first)
        self.assertIn("KEEP(*(a.*))", first)
        self.assertLess(first.index(".new :"), first.index(".old :"))
        self.assertIn(".b (NOLOAD) :", second)
        self.assertIn("KEEP(*(b.*))", second)
        self.assertIn("} > RAM", second)
        with self.assertRaisesRegex(ValueError, "Ambiguous output section"):
            update(source + "SECTIONS { .a : {} }", sections)
        with self.assertRaisesRegex(ValueError, "Unpaired managed block"):
            update(source.replace("/* mrX sections end: .old */", ""), sections)

    def test_sections_upsert_and_idempotency(self) -> None:
        toml_text = (
            "[[section]]\n"
            'name = "init"\n'
            'input = ".mr_init.*"\n'
            'output = ".rodata"\n'
            "keep = true\n"
            "sort = true\n"
            'comment = "init table"\n'
        )
        ld_text = (
            "SECTIONS\n"
            "{\n"
            "    .rodata :\n"
            "    {\n"
            "        /* user brace } in comment */\n"
            "        *(.rodata*)\n"
            "    }\n"
            "}\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            cfg = root / "sections.toml"
            ld = root / "link.ld"
            cfg.write_text(toml_text, encoding="utf-8")
            ld.write_text(ld_text, encoding="utf-8")

            self.assertEqual(
                _run_cmd(SectionsCommand(), ["-i", str(ld), "-c", str(cfg)], root),
                0,
            )
            first = ld.read_text(encoding="utf-8")
            self.assertIn("/* @mrX: init table */", first)
            self.assertIn("KEEP(*(SORT(.mr_init.*)))", first)
            self.assertIn("*(.rodata*)", first)

            # Second run should be idempotent
            self.assertEqual(
                _run_cmd(SectionsCommand(), ["-i", str(ld), "-c", str(cfg)], root),
                0,
            )
            self.assertEqual(ld.read_text(encoding="utf-8"), first)

    def test_sections_preview_and_separate_output_preserve_handwritten_rules(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "sections.toml").write_text(
                '[[section]]\nname = "manual"\ninput = ".manual.*"\noutput = ".text"\n'
                'keep = true\nsort = false\n'
                '[[section]]\nname = "init"\ninput = "mr_initcall.*"\noutput = ".text"\n'
                'keep = true\nsort = true\n'
                '[[section]]\nname = "extra"\ninput = ".extra.*"\noutput = ".extra"\n'
                'keep = false\nsort = false\n',
                encoding="utf-8")
            original = (
                b"/* SECTIONS { .text : { } } */\r\n"
                b'SECTIONS { ".text" /* fake : { */ (NOLOAD) : {\r\n'
                b"   /* hand-written */\r\n"
                b"   KEEP(*(.manual.*))\r\n"
                b"   /* @mrX: obsolete */\r\n"
                b"   *(.obsolete.*)\r\n"
                b"} }\r\n"
            )
            (root / "input.ld").write_bytes(original)
            result = root / "gen" / "output.ld"
            args = ["-i", "input.ld", "-o", "gen/output.ld"]
            stdout = StringIO()
            console = Console(stdout=stdout, stderr=StringIO(), color=False)
            self.assertEqual(_run_cmd(SectionsCommand(), args + ["--dry-run"], root,
                                      console=console), 0)
            self.assertIn("+    KEEP(*(SORT(mr_initcall.*)))", stdout.getvalue())
            self.assertFalse(result.parent.exists())

            self.assertEqual(_run_cmd(SectionsCommand(), args, root), 0)
            updated = result.read_bytes()
            self.assertEqual((root / "input.ld").read_bytes(), original)
            self.assertIn(b"/* SECTIONS { .text : { } } */\r\n", updated)
            self.assertIn(b"   /* hand-written */\r\n   KEEP(*(.manual.*))\r\n", updated)
            self.assertEqual(updated.count(b"KEEP(*(.manual.*))"), 1)
            self.assertNotIn(b".obsolete.*", updated)
            self.assertIn(b".extra :\r\n", updated)
            self.assertNotIn(b"\n", updated.replace(b"\r\n", b""))

            os.utime(result, (1_700_000_000, 1_700_000_000))
            mtime = result.stat().st_mtime_ns
            self.assertEqual(_run_cmd(SectionsCommand(), ["-i", "gen/output.ld"], root), 0)
            self.assertEqual(result.read_bytes(), updated)
            self.assertEqual(result.stat().st_mtime_ns, mtime)

    def test_sections_merges_configs_align_symbols_regions_and_check(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            base_cfg = root / "base.toml"
            ext_cfg = root / "ext.toml"
            conflict_cfg = root / "conflict.toml"
            ld = root / "link.ld"

            base_cfg.write_text(
                '[[section]]\nname = "init"\ninput = "mr_initcall.*"\n'
                'output = ".text"\nkeep = true\nsort = true\ncomment = "Initcall"\n',
                encoding="utf-8")
            ext_cfg.write_text(
                '[[section]]\nname = "xrpc"\ninput = "xrpc_svc.*"\n'
                'output = ".text"\nkeep = true\nsort = true\nalign = 4\n'
                'start_symbol = "__xrpc_start"\nend_symbol = "__xrpc_end"\n'
                'comment = "xRPC"\n\n'
                '[[section]]\nname = "xnoinit"\ninput = ".xnoinit.*"\n'
                'output = ".xnoinit"\nkeep = false\nsort = false\n'
                'type = "NOLOAD"\nregion = "RAM"\n',
                encoding="utf-8")
            conflict_cfg.write_text(
                '[[section]]\nname = "init"\ninput = "other.*"\n'
                'output = ".text"\nkeep = true\nsort = false\n',
                encoding="utf-8")
            ld.write_text(
                "SECTIONS\n{\n    .text :\n    {\n        *(.text*)\n    }\n}\n",
                encoding="utf-8")

            # --check fails before update and does not modify linker script
            before = ld.read_text(encoding="utf-8")
            self.assertNotEqual(
                _run_cmd(SectionsCommand(), [
                    "-i", str(ld), "-c", str(base_cfg), "-c", str(ext_cfg), "--check"
                ], root),
                0,
            )
            self.assertEqual(ld.read_text(encoding="utf-8"), before)

            # Conflicting section names across configs must fail
            self.assertNotEqual(
                _run_cmd(SectionsCommand(), [
                    "-i", str(ld), "-c", str(base_cfg), "-c", str(conflict_cfg)
                ], root),
                0,
            )

            # Merge and inject both configs
            self.assertEqual(
                _run_cmd(SectionsCommand(), [
                    "-i", str(ld), "-c", str(base_cfg), "-c", str(ext_cfg)
                ], root),
                0,
            )
            first = ld.read_text(encoding="utf-8")
            self.assertIn("/* @mrX: Initcall */", first)
            self.assertIn("/* @mrX: xRPC */", first)
            self.assertIn(". = ALIGN(4);", first)
            self.assertIn("PROVIDE(__xrpc_start = .);", first)
            self.assertIn("KEEP(*(SORT(xrpc_svc.*)))", first)
            self.assertIn("PROVIDE(__xrpc_end = .);", first)
            self.assertIn(".xnoinit (NOLOAD) :", first)
            self.assertIn("} > RAM", first)

            # Re-running is idempotent and --check now passes
            self.assertEqual(
                _run_cmd(SectionsCommand(), [
                    "-i", str(ld), "-c", str(base_cfg), "-c", str(ext_cfg)
                ], root),
                0,
            )
            self.assertEqual(ld.read_text(encoding="utf-8"), first)
            self.assertEqual(
                _run_cmd(SectionsCommand(), [
                    "-i", str(ld), "-c", str(base_cfg), "-c", str(ext_cfg), "--check"
                ], root),
                0,
            )

    def test_sections_standalone_insert_fragment_mode(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            cfg = root / "sections.toml"
            out = root / "gen" / "mrx_sections.lds"
            cfg.write_text(
                '[[section]]\nname = "init"\ninput = "mr_initcall.*"\n'
                'output = ".mrx_tables"\nkeep = true\nsort = true\nalign = 4\n'
                'start_symbol = "__mr_init_start"\nend_symbol = "__mr_init_end"\n'
                'region = "FLASH"\n',
                encoding="utf-8")

            # Missing -o or combining with -i must fail
            self.assertNotEqual(
                _run_cmd(SectionsCommand(), ["--insert-after", ".rodata"], root), 0
            )
            self.assertNotEqual(
                _run_cmd(SectionsCommand(), [
                    "--insert-after", ".rodata", "-i", "foo.ld", "-o", str(out)
                ], root),
                0,
            )

            # --check fails when fragment does not exist yet
            self.assertNotEqual(
                _run_cmd(SectionsCommand(), [
                    "--insert-after", ".rodata", "-o", str(out), "--check"
                ], root),
                0,
            )

            # Generate fragment
            self.assertEqual(
                _run_cmd(SectionsCommand(), [
                    "--insert-after", ".rodata", "-o", str(out)
                ], root),
                0,
            )
            text = out.read_text(encoding="utf-8")
            self.assertIn("SECTIONS\n{", text)
            self.assertIn(".mrx_tables :", text)
            self.assertIn(". = ALIGN(4);", text)
            self.assertIn("PROVIDE(__mr_init_start = .);", text)
            self.assertIn("KEEP(*(SORT(mr_initcall.*)))", text)
            self.assertIn("PROVIDE(__mr_init_end = .);", text)
            self.assertIn("} > FLASH", text)
            self.assertIn("INSERT AFTER .rodata;", text)

            # --check passes now
            self.assertEqual(
                _run_cmd(SectionsCommand(), [
                    "--insert-after", ".rodata", "-o", str(out), "--check"
                ], root),
                0,
            )

            # --insert-before also works
            before_out = root / "gen" / "before.lds"
            self.assertEqual(
                _run_cmd(SectionsCommand(), [
                    "--insert-before", ".data", "-o", str(before_out)
                ], root),
                0,
            )
            self.assertIn("INSERT BEFORE .data;", before_out.read_text(encoding="utf-8"))

    def test_platform_recursive_glob_and_invalid_destinations(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "src" / "drivers" / "nested"
            source.mkdir(parents=True)
            (source / "driver.c").touch()
            (source.parent / "port.c").touch()
            paths = PlatformCommand._resolve_glob_sources(root, "src/**/*")
            self.assertEqual(sorted(path.as_posix() for _, path in paths),
                             ["drivers/nested/driver.c", "drivers/port.c"])
            for destination in (".platform/manifest.json", "../outside.c", "a/b"):
                with self.subTest(destination=destination):
                    (root / "install.toml").write_text(
                        '[platform]\nname = "demo"\n'
                        '[[platform.add]]\nsrc = "src/drivers/port.c"\ndst = "a"\n'
                        '[[platform.add]]\nsrc = "src/drivers/nested/driver.c"\n'
                        f'dst = "{destination}"\n', encoding="utf-8")
                    rc = _run_cmd(PlatformCommand(), [
                        "install", "-i", "install.toml", "-o", "out",
                    ], root, console=Console(StringIO(), StringIO()))
                    self.assertNotEqual(rc, 0)
                    self.assertFalse((root / "out").exists())
                    self.assertFalse((root / "outside.c").exists())

    def test_platform_install_change_detect_and_uninstall(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            src_dir = root / "src"
            dst_dir = root / "dst"
            src_dir.mkdir()
            dst_dir.mkdir()
            (src_dir / "a.c").write_text("new-a", encoding="utf-8")
            (dst_dir / "a.c").write_text("old-a", encoding="utf-8")
            toml_path = root / "board.toml"
            toml_path.write_text(
                '[dir]\nsrc = "src"\ndst = "dst"\n\n'
                '[platform]\nname = "demo"\n\n'
                '[[platform.add]]\nsrc = "a.c"\ndst = "a.c"\n',
                encoding="utf-8",
            )

            self.assertEqual(
                _run_cmd(PlatformCommand(), ["install", "-i", str(toml_path)], root),
                0,
            )
            self.assertEqual((dst_dir / "a.c").read_text(encoding="utf-8"), "new-a")

            # Mutate installed file; uninstall without --force must fail
            (dst_dir / "a.c").write_text("edited", encoding="utf-8")
            self.assertNotEqual(
                _run_cmd(PlatformCommand(), ["uninstall", "-i", str(toml_path)], root),
                0,
            )

            # Uninstall with --force restores original file
            self.assertEqual(
                _run_cmd(PlatformCommand(),
                         ["uninstall", "-i", str(toml_path), "--force"], root),
                0,
            )
            self.assertEqual((dst_dir / "a.c").read_text(encoding="utf-8"), "old-a")

    def test_platform_output_override_and_uninstall_preview(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "port.c").write_text("port\n", encoding="utf-8")
            (root / "install.toml").write_text(
                '[dir]\nsrc = "."\ndst = "default"\n'
                '[platform]\nname = "demo"\n'
                '[[platform.add]]\nsrc = "port.c"\ndst = "platform/"\n',
                encoding="utf-8")
            target = root / "build" / "platform" / "port.c"
            install = ["install", "-i", "install.toml", "-o", "build"]
            success = _run_cmd(PlatformCommand(), install + ["--dry-run"], root)
            self.assertEqual(success, 0)
            self.assertFalse((root / "build").exists())
            self.assertEqual(_run_cmd(PlatformCommand(), install, root), 0)
            self.assertEqual(target.read_text(encoding="utf-8"), "port\n")
            self.assertFalse((root / "default").exists())
            self.assertNotEqual(
                _run_cmd(PlatformCommand(), install + ["--dry-run"], root), 0)

            target.write_text("edited\n", encoding="utf-8")
            stdout = StringIO()
            console = Console(stdout=stdout, stderr=StringIO(), color=False)
            self.assertEqual(_run_cmd(PlatformCommand(), ["status", "-o", "build"],
                                      root, console=console), 0)
            self.assertIn("build/platform/port.c", stdout.getvalue())
            uninstall = ["uninstall", "-o", "build"]
            self.assertNotEqual(
                _run_cmd(PlatformCommand(), uninstall + ["--dry-run"], root), 0)
            self.assertEqual(
                _run_cmd(PlatformCommand(), uninstall + ["--force", "--dry-run"], root), 0)
            self.assertEqual(target.read_text(encoding="utf-8"), "edited\n")

            target.unlink()
            target.mkdir()
            unrelated = target / "keep.txt"
            unrelated.touch()
            self.assertNotEqual(
                _run_cmd(PlatformCommand(), uninstall + ["--force"], root), 0)
            self.assertTrue(unrelated.is_file())
            self.assertTrue((root / "build" / ".platform" / "manifest.json").is_file())

    def test_platform_uninstall_checks_all_backups_before_restoring(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "install.toml").write_text(
                '[platform]\nname = "demo"\n'
                '[[platform.add]]\nsrc = "src"\ndst = "."\n',
                encoding="utf-8")
            (root / "src").mkdir()
            (root / "out").mkdir()
            for name in ("a.c", "b.c"):
                (root / "src" / name).write_text("new", encoding="utf-8")
                (root / "out" / name).write_text("old", encoding="utf-8")
            self.assertEqual(_run_cmd(PlatformCommand(), [
                "install", "-i", "install.toml", "-o", "out",
            ], root), 0)
            backup = root / "out" / ".platform" / "previous" / "files" / "b.c"
            backup.write_text("corrupt", encoding="utf-8")

            self.assertNotEqual(_run_cmd(PlatformCommand(), [
                "uninstall", "-o", "out", "--force",
            ], root), 0)
            for name in ("a.c", "b.c"):
                self.assertEqual((root / "out" / name).read_text(encoding="utf-8"), "new")

    def test_mdk_add_del_and_rename(self) -> None:
        uvprojx = (
            '<?xml version="1.0" encoding="UTF-8" standalone="no" ?>\n'
            "<Project>\n"
            "  <Targets>\n"
            "    <Target>\n"
            "      <TargetName>Demo</TargetName>\n"
            "      <TargetOption><TargetCommonOption>"
            "<OutputName>Demo</OutputName>"
            "</TargetCommonOption></TargetOption>\n"
            "      <Groups></Groups>\n"
            "    </Target>\n"
            "  </Targets>\n"
            "</Project>\n"
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            proj = root / "Demo.uvprojx"
            src = root / "main.c"
            proj.write_text(uvprojx, encoding="utf-8")
            src.write_text("int main(void) { return 0; }\n", encoding="utf-8")

            self.assertEqual(
                _run_cmd(MDKCommand(),
                         ["add", "-p", str(proj), "-s", str(src)], root),
                0,
            )
            self.assertIn("main.c", proj.read_text(encoding="utf-8"))

            self.assertEqual(
                _run_cmd(MDKCommand(),
                         ["del", "-p", str(proj), "-s", str(src)], root),
                0,
            )
            self.assertNotIn("main.c", proj.read_text(encoding="utf-8"))

            self.assertEqual(
                _run_cmd(MDKCommand(),
                         ["rename", "-p", str(proj), "-n", "Renamed"], root),
                0,
            )
            renamed = root / "Renamed.uvprojx"
            self.assertTrue(renamed.is_file())
            self.assertIn("<TargetName>Renamed</TargetName>",
                          renamed.read_text(encoding="utf-8"))

    def test_mdk_auto_groups_skip_hidden_trees_and_delete_visible_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            project = root / "Demo.uvprojx"
            project.write_text(
                "<Project><Targets><Target><TargetName>Demo</TargetName>"
                "</Target></Targets></Project>", encoding="utf-8")
            for name in ("top.c", "empty/.cache/data.c", "lib/.private.c",
                         "lib/a.c", "lib/b.c", "lib/sub/item.c", ".git/blob"):
                path = root / "src" / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
            self.assertEqual(_run_cmd(MDKCommand(), ["add", "-s", "src"], root), 0)
            xml = parse(project)
            self.assertEqual([node.text for node in xml.findall(".//GroupName")],
                             ["lib", "lib/sub"])
            self.assertEqual([node.text for node in xml.findall(".//FileName")],
                             ["a.c", "b.c", "item.c"])
            (root / "src" / "lib" / "b.c").unlink()
            self.assertEqual(_run_cmd(MDKCommand(), ["del", "-s", "src"], root), 0)
            xml = parse(project)
            self.assertEqual([node.text for node in xml.findall(".//GroupName")], ["lib"])
            self.assertEqual([node.text for node in xml.findall(".//FileName")], ["b.c"])

    def test_mdk_sync_reuses_group_after_removing_its_last_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            project = root / "Demo.uvprojx"
            project.write_text(
                "<Project><Targets><Target><TargetName>Demo</TargetName>"
                "<Groups><Group><GroupName>Sources</GroupName><Files><File>"
                "<FileName>old.c</FileName><FileType>1</FileType>"
                r"<FilePath>src\old.c</FilePath>"
                "</File></Files></Group></Groups></Target></Targets></Project>",
                encoding="utf-8")
            source = root / "src"
            source.mkdir()
            (source / "new.c").touch()
            args = ["sync", "-p", str(project), "-s", str(source),
                    "-g", "Sources", "--keep-empty-groups"]
            self.assertEqual(_run_cmd(MDKCommand(), args, root), 0)
            first = project.read_bytes()
            groups = parse(project).findall("./Targets/Target/Groups/Group")
            self.assertEqual(len(groups), 1)
            self.assertEqual([file.text for file in groups[0].findall(
                "./Files/File/FilePath")], [r"src\new.c"])
            self.assertEqual(_run_cmd(MDKCommand(), args, root), 0)
            self.assertEqual(project.read_bytes(), first)

    def test_mdk_rename_restores_files_when_second_xml_install_fails(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            project = root / "Demo.uvprojx"
            option = root / "Demo.uvoptx"
            project.write_text(
                "<Project><Targets><Target><TargetName>Demo</TargetName>"
                "</Target></Targets></Project>", encoding="utf-8")
            option.write_text("<ProjectOpt><Target><TargetName>Demo</TargetName>"
                              "</Target></ProjectOpt>", encoding="utf-8")
            before = {path.name: path.read_bytes() for path in root.iterdir()}
            replace = os.replace

            def fail_on_option_install(source, destination):
                if source.suffix == ".tmp" and destination.name == "Renamed.uvoptx":
                    raise PermissionError("simulated option install failure")
                return replace(source, destination)

            with patch("plugins.mdk.mdk.os.replace", side_effect=fail_on_option_install):
                self.assertNotEqual(_run_cmd(MDKCommand(), [
                    "rename", "-p", str(project), "-n", "Renamed",
                ], root), 0)
            self.assertEqual({path.name: path.read_bytes() for path in root.iterdir()},
                             before)

    def test_mdk_sync_previews_and_preserves_excluded_entries(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            project = root / "Demo.uvprojx"
            project.write_text(
                "<Project><Targets><Target><TargetName>Demo</TargetName>"
                "<Groups><Group><GroupName>Sources</GroupName><Files>"
                "<File><FileName>old.c</FileName>"
                r"<FilePath>src\old.c</FilePath></File>"
                "<File><FileName>ignored.c</FileName>"
                r"<FilePath>src\ignored.c</FilePath></File>"
                "</Files></Group></Groups></Target></Targets></Project>",
                encoding="utf-8")
            source = root / "src"
            for name in ("main.c", "nested/ignored.c", "vendor/board.c",
                         "vendor/sub/more.c", "nested/mock_usb.c", "nested/ok.c"):
                path = source / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()

            args = ["sync", "-s", "src", "-g", "Sources",
                    "--exclude", "ignored.c", "-x", r"vendor\*", "-x", "mock_*.c"]
            before = project.read_bytes()
            stdout = StringIO()
            console = Console(stdout=stdout, stderr=StringIO(), color=False)
            self.assertEqual(_run_cmd(MDKCommand(), args + ["--dry-run"], root,
                                      console=console), 0)
            self.assertEqual(project.read_bytes(), before)
            preview = stdout.getvalue()
            self.assertIn("2 to add, 1 to remove", preview)
            self.assertIn(r"Exclude: src\vendor\sub\more.c", preview)
            self.assertIn(r"Exclude: src\ignored.c (keep existing entry)", preview)

            other = root / "Other.uvproj"
            other.write_bytes(before)
            self.assertNotEqual(_run_cmd(MDKCommand(), args, root, console=console), 0)
            self.assertEqual(project.read_bytes(), before)
            self.assertEqual(_run_cmd(MDKCommand(), args + ["-p", project.name],
                                      root, console=console), 0)
            self.assertEqual(other.read_bytes(), before)
            files = {file.text for file in parse(project).findall(".//FilePath")}
            self.assertEqual(files, {r"src\ignored.c", r"src\main.c", r"src\nested\ok.c"})


if __name__ == "__main__":
    unittest.main()
