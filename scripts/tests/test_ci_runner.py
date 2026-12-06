"""Regression tests for CI configuration and runner safety."""

from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import kconfiglib

from ci import run
from ci.platforms import compile as vendor_compile
from ci.platforms.stm32 import compile as stm32_compile


class CIRunnerTests(unittest.TestCase):
    def test_compiler_architecture(self):
        self.assertTrue(run.compiler_matches("i686-w64-mingw32", run.TARGETS["win32"]))
        self.assertFalse(run.compiler_matches("x86_64-w64-mingw32", run.TARGETS["win32"]))
        self.assertTrue(run.compiler_matches("x86_64-w64-mingw32", run.TARGETS["win64"]))
        self.assertFalse(run.compiler_matches("i686-w64-mingw32", run.TARGETS["win64"]))
        self.assertTrue(run.compiler_matches("arm-none-eabi", run.TARGETS["arm-none-eabi"]))
        self.assertTrue(run.compiler_matches("riscv64-unknown-elf", run.TARGETS["riscv32"]))

    def test_response_file_paths(self):
        self.assertEqual(run.response_file_arg(PurePosixPath("/tmp/ci build/test.o")),
                         '"/tmp/ci build/test.o"')
        self.assertEqual(run.response_file_arg(PurePosixPath('/tmp/a"b\\c.o')),
                         '"/tmp/a\\"b\\\\c.o"')

    def test_platform_guard(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            with patch.object(run, "ROOT", root):
                self.assertFalse(run.platform_is_installed(run.TARGETS["win64"]))
                installed = root / "platform" / "platform.c"
                installed.parent.mkdir()
                installed.write_text("foreign platform", encoding="utf-8")
                with self.assertRaisesRegex(SystemExit, "existing platform differs"):
                    run.platform_is_installed(run.TARGETS["win64"])
                with self.assertRaisesRegex(SystemExit, "uninstalled platform"):
                    run.platform_is_installed(run.TARGETS["arm-none-eabi"])

    def test_workspace_lock(self):
        # Use a second process: an independent CI invocation must fail fast.
        code = (
            "from pathlib import Path; import sys; from ci import run\n"
            "run.ROOT = Path(sys.argv[1])\n"
            "with run.workspace_lock(): pass\n"
        )
        checkout = run.ROOT
        with tempfile.TemporaryDirectory() as directory, patch.object(run, "ROOT", Path(directory)):
            command = [sys.executable, "-c", code, directory]
            with run.workspace_lock():
                result = subprocess.run(command, cwd=checkout, capture_output=True, text=True,
                                        timeout=10)
                self.assertEqual(result.returncode, 1)
                self.assertIn("another CI target is running", result.stderr)
            subprocess.run(command, cwd=checkout, check=True, timeout=10)

    def test_platform_cleanup(self):
        # None is compile_sources' early failure return. SystemExit is a failed native test.
        for failure in ("compile", "test", None):
            for cleanup_exit in (0, 7):
                with self.subTest(failure=failure, cleanup_exit=cleanup_exit):
                    self.check_platform_cleanup(failure, cleanup_exit)

    def check_platform_cleanup(self, failure, cleanup_exit):
        def command(cmd, **kwargs):
            if cmd[2:4] == ["platform", "uninstall"] and cleanup_exit:
                raise SystemExit(cleanup_exit)
            if len(cmd) == 1 and failure == "test":
                raise SystemExit(2)

        with tempfile.TemporaryDirectory() as directory:
            args = run.parse_args(["--build-dir", directory])
            sources = None if failure == "compile" else []
            stderr = StringIO()
            with (patch.object(run, "ROOT", Path(directory)),
                  patch.object(run, "prepare_toolchain_env", return_value=("gcc", None, {})),
                  patch.object(run, "prepare_generated_files", return_value=(None, [])),
                  patch.object(run, "compile_sources", return_value=sources),
                  patch.object(run, "link_binary"),
                  patch.object(run, "run_cmd", side_effect=command) as run_cmd,
                  redirect_stderr(stderr)):
                exit_code = 2 if failure == "test" else cleanup_exit if failure is None else 0
                if exit_code:
                    with self.assertRaises(SystemExit) as raised:
                        run.run_target(args)
                    self.assertEqual(raised.exception.code, exit_code)
                else:
                    self.assertEqual(run.run_target(args), 1 if failure == "compile" else 0)
                self.assertEqual(run_cmd.call_args_list[0].args[0][2:4], ["platform", "install"])
                self.assertEqual(run_cmd.call_args.args[0][2:4], ["platform", "uninstall"])
                self.assertEqual("platform cleanup also failed" in stderr.getvalue(),
                                 bool(failure and cleanup_exit))

    def test_coverage_min_lines(self):
        for minimum in ("0", "80", "100"):
            args = run.parse_args(["--coverage", "--coverage-min-lines", minimum])
            self.assertEqual(args.coverage_min_lines, int(minimum))
        for options in (["--coverage-min-lines", "80"],
                        ["--coverage", "--coverage-min-lines", "-1"],
                        ["--coverage", "--coverage-min-lines", "101"]):
            with self.subTest(options=options), redirect_stderr(StringIO()):
                with self.assertRaises(SystemExit) as raised:
                    run.parse_args(options)
                self.assertEqual(raised.exception.code, 2)

    def test_coverage_failure(self):
        with tempfile.TemporaryDirectory() as directory:
            build_dir = Path(directory)
            obj_dir = build_dir / "obj"
            obj_dir.mkdir()
            for name in ("old.gcno", "old.gcda", "old.o"):
                (obj_dir / name).touch()

            def compile_sources(*args):
                self.assertEqual(list(obj_dir.iterdir()), [obj_dir / "old.o"])
                return []

            def command(cmd, **kwargs):
                if cmd[1:3] == ["-m", "gcovr"]:
                    self.assertEqual(cmd[-2:], ["--fail-under-line", "80"])
                    return subprocess.CompletedProcess(cmd, 2)
                return subprocess.CompletedProcess(cmd, 0)

            args = run.parse_args(["--build-dir", directory, "--coverage", "--coverage-min-lines", "80"])
            with (patch.object(run, "ROOT", build_dir),
                  patch.object(run, "prepare_toolchain_env", return_value=("gcc", None, {"PATH": ""})),
                  patch.object(run, "prepare_generated_files", return_value=(None, [])),
                  patch.object(run, "compile_sources", side_effect=compile_sources),
                  patch.object(run, "link_binary"),
                  patch.object(run.shutil, "which", return_value=None),
                  patch.object(run.subprocess, "run", side_effect=command) as subprocess_run):
                with self.assertRaises(SystemExit) as raised:
                    run.run_target(args)
                self.assertEqual(raised.exception.code, 2)
                self.assertEqual(subprocess_run.call_args.args[0][2:4], ["platform", "uninstall"])

    def test_stale_reports_removed_on_failed_coverage_build(self):
        with tempfile.TemporaryDirectory() as directory, patch.object(run, "ROOT", Path(directory)):
            build_dir = Path(directory) / "build"
            html = build_dir / "coverage"
            html.mkdir(parents=True)
            (html / "index.html").touch()
            xml = build_dir / "coverage.xml"
            xml.touch()
            retained = build_dir / "build.log"
            retained.touch()
            with patch.object(run, "prepare_toolchain_env", side_effect=SystemExit(7)):
                args = run.parse_args(["--build-dir", str(build_dir), "--coverage"])
                with self.assertRaises(SystemExit) as raised:
                    run.run_target(args)
            self.assertEqual(raised.exception.code, 7)
            self.assertFalse(html.exists())
            self.assertFalse(xml.exists())
            self.assertTrue(retained.exists())

    def test_compile_timeout(self):
        src = run.ROOT / "ci/win/main.c"
        with patch.object(run.subprocess, "run", side_effect=subprocess.TimeoutExpired("gcc", 180)) as cc:
            source, _, status, output = run.compile_one("gcc", src, Path("obj"), [], [], {})
        self.assertEqual(cc.call_args.kwargs["timeout"], 180)
        self.assertEqual(source, src)
        self.assertNotEqual(status, 0)
        self.assertIn(f"compilation timed out: {src}", output)

    def test_vendor_compile_timeout_keeps_other_results(self):
        def command(cmd, **kwargs):
            if cmd[0] == "gcc":
                self.assertEqual(kwargs["timeout"], 180)
                if Path(cmd[-3]).name == "clock.c":
                    raise subprocess.TimeoutExpired(cmd, 180)
            else:
                self.assertEqual(kwargs["timeout"], 60)
                if cmd[2] == "kconfig":
                    config = Path(cmd[cmd.index("-c") + 1]).read_text(encoding="utf-8")
                    defines = [f"#define {line.removeprefix('CONFIG_').removesuffix('=y')} 1"
                               for line in config.splitlines() if line.endswith("=y")]
                    Path(cmd[-1]).write_text("\n".join(["#define MR_USE_STM32 1", *defines]),
                                             encoding="utf-8")
            return subprocess.CompletedProcess(cmd, 0, "", "")

        for implementation in (vendor_compile, stm32_compile):
            with self.subTest(module=implementation.__name__), tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                work = root / "work"
                work.mkdir()
                (root / "platform/port").mkdir(parents=True)
                (root / "platform/port/clock.c").touch()
                (root / "platform/platform.c").touch()
                (work / "stm32f1xx_hal_conf_template.h").touch()
                output = StringIO()
                with (patch.object(implementation, "ROOT", root),
                      patch.object(stm32_compile, "sdk_headers", return_value=[work, work]),
                      patch.object(vendor_compile, "ch32_setup",
                                   return_value=([], [], ("gpio/gpio",), ["CH32V00X"])),
                      patch.object(implementation.subprocess, "run", side_effect=command),
                      redirect_stdout(output)):
                    if implementation is stm32_compile:
                        self.assertFalse(implementation.compile_platform("f103", "gcc", work, False))
                    else:
                        self.assertFalse(implementation.compile_platform("gcc", "ch32v003", work, False))
                log = output.getvalue().replace("\\", "/")
                self.assertIn("FAIL platform/port/clock.c", log)
                self.assertIn("Compilation timed out after 180s", log)
                self.assertIn("PASS platform/drivers/gpio/gpio.c", log)

    def test_riscv_loop_modes(self):
        preset = run.ROOT / "ci/win/configs/xvm_ctf.config"
        accel = "CONFIG_MR_USE_MODULE_XVM_RISCV32_LOOP_ACCEL"
        shared = "CONFIG_MR_USE_MODULE_XVM_RISCV32_LOOP_SHARED"
        for mode, expected in (
            ("off", [f"# {accel} is not set", f"# {shared} is not set"]),
            ("shared", [f"{accel}=y", f"{shared}=y"]),
            ("private", [f"{accel}=y", f"# {shared} is not set"]),
        ):
            with self.subTest(mode=mode), tempfile.TemporaryDirectory() as directory:
                effective = run.build_effective_preset(preset, Path(directory), mode)
                switches = [line for line in effective.read_text(encoding="utf-8").splitlines()
                            if accel in line or shared in line]
                self.assertEqual(switches, expected)

    def test_sdk_revision_selection(self):
        for upstream in (False, True):
            with self.subTest(upstream=upstream):
                with patch.object(vendor_compile, "checkout_headers") as checkout:
                    for target, (_, revision, *_) in vendor_compile.CH32.items():
                        vendor_compile.ch32_setup(Path("."), target, upstream)
                        self.assertEqual(checkout.call_args.args[2], "HEAD" if upstream else revision)
                    vendor_compile.zynq_setup(Path("."), upstream)
                    expected = "HEAD" if upstream else vendor_compile.ZYNQ_REVISION
                    self.assertEqual(checkout.call_args.args[2], expected)

                with patch.object(stm32_compile, "sdk_headers", side_effect=RuntimeError("stop")) as sdk:
                    for chip, (_, revision, *_) in stm32_compile.CHIPS.items():
                        with self.assertRaisesRegex(RuntimeError, "^stop$"):
                            stm32_compile.compile_platform(chip, "arm-none-eabi-gcc", Path("."), upstream)
                        self.assertEqual(sdk.call_args.args[2], "HEAD" if upstream else revision)

    def test_all_presets_and_normalization(self):
        # Parse a private Kconfig tree: do not install/uninstall local platforms.
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for source in (run.ROOT / "include").rglob("Kconfig"):
                if not source.is_file() or "platform" in source.relative_to(run.ROOT / "include").parts:
                    continue
                dest = root / source.relative_to(run.ROOT)
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source, dest)
            shutil.copyfile(run.ROOT / "Kconfig", root / "Kconfig")
            (root / "ci" / "baremetal").mkdir(parents=True)
            shutil.copyfile(run.ROOT / "ci/baremetal/Kconfig", root / "ci/baremetal/Kconfig")
            normalized = root / ".config"

            for rel_preset, target in (
                ("baremetal/configs/minimal", "arm-none-eabi"),
                ("baremetal/configs/extra", "arm-none-eabi"),
                ("baremetal/configs/test", "arm-none-eabi"),
                ("win/configs/test", "win64"),
                ("win/configs/win32", "win32"),
                ("win/configs/host_libc", "win64"),
                ("win/configs/xvm_ctf", "win64"),
            ):
                with self.subTest(preset=rel_preset):
                    host = target.startswith("win")
                    if host:
                        dest = root / "include/mrX/platform/Kconfig"
                        dest.parent.mkdir(parents=True, exist_ok=True)
                        shutil.copyfile(run.ROOT / "arch/win/include/platform/Kconfig", dest)
                    kconfig = root / ("Kconfig" if host else "ci/baremetal/Kconfig")
                    preset = run.ROOT / "ci" / (rel_preset + ".config")
                    config = kconfiglib.Kconfig(str(kconfig), warn=False)
                    config.load_config(str(preset))
                    config.write_config(str(normalized))
                    run.validate_config(preset, normalized, kconfig, run.TARGETS[target])

            invalid = root / "invalid.config"
            invalid.write_text((run.ROOT / "ci/win/configs/host_libc.config").read_text(encoding="utf-8")
                               + "\nCONFIG_MR_CI_UNKNOWN=y\n", encoding="utf-8")
            with self.assertRaisesRegex(SystemExit, "MR_CI_UNKNOWN"):
                run.validate_config(invalid, normalized, root / "Kconfig", run.TARGETS["win64"])

            disabled = root / "disabled.config"
            disabled.write_text("# CONFIG_MR_USE_MALLOC is not set\n", encoding="utf-8")
            config = kconfiglib.Kconfig(str(root / "Kconfig"), warn=False)
            config.load_config(str(disabled))
            config.write_config(str(normalized))
            with self.assertRaisesRegex(SystemExit, "MR_USE_MALLOC"):
                run.validate_config(disabled, normalized, root / "Kconfig", run.TARGETS["win64"])


if __name__ == "__main__":
    unittest.main()
