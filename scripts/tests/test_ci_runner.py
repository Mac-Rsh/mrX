"""Regression tests for CI configuration and runner safety."""

from contextlib import redirect_stderr, redirect_stdout
from io import StringIO
from pathlib import Path, PurePosixPath
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import kconfiglib

from ci import run
from ci.consumer import run as consumer_run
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

    def test_werror_argument(self):
        for target in ("win64", "win32", "arm-none-eabi", "riscv32"):
            args = run.parse_args(["--target", target, "--werror"])
            self.assertTrue(args.werror)
        with redirect_stderr(StringIO()):
            with self.assertRaises(SystemExit) as raised:
                run.parse_args(["--only-scripts", "--werror"])
            self.assertEqual(raised.exception.code, 2)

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
            gcov = build_dir / "toolchain bin" / "gcov"
            obj_dir.mkdir()
            for name in ("old.gcno", "old.gcda", "old.o"):
                (obj_dir / name).touch()

            def compile_sources(*args):
                self.assertEqual(list(obj_dir.iterdir()), [obj_dir / "old.o"])
                return []

            def command(cmd, **kwargs):
                if cmd[1:3] == ["-m", "gcovr"]:
                    gcov_command = cmd[cmd.index("--gcov-executable") + 1]
                    self.assertEqual(shlex.split(gcov_command), [gcov.as_posix()])
                    self.assertEqual(cmd[-2:], ["--fail-under-line", "80"])
                    return subprocess.CompletedProcess(cmd, 2)
                return subprocess.CompletedProcess(cmd, 0)

            args = run.parse_args(["--build-dir", directory, "--coverage", "--coverage-min-lines", "80"])
            with (patch.object(run, "ROOT", build_dir),
                  patch.object(run, "prepare_toolchain_env", return_value=("gcc", None, {"PATH": ""})),
                  patch.object(run, "prepare_generated_files", return_value=(None, [])),
                  patch.object(run, "compile_sources", side_effect=compile_sources),
                  patch.object(run, "link_binary"),
                  patch.object(run.shutil, "which", return_value=str(gcov)),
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

    def test_stm32_i2c_compile_coverage(self) -> None:
        """Ensure both I2C IP generations compile real driver instances."""
        with tempfile.TemporaryDirectory() as directory:
            for chip in ("f407", "h563", "h743"):
                with self.subTest(chip=chip):
                    drivers = stm32_compile.CHIPS[chip][4].split()
                    self.assertIn("I2C", drivers)
                    self.assertIn("GPIO", drivers)
                    self.assertEqual(stm32_compile.HAL_MODULES["I2C"], "I2C")

                    output = Path(directory) / f"{chip}.h"
                    subprocess.run([
                        sys.executable, "-B", "scripts", "htc",
                        "--no-cpp", "--require-binding", "--strict-bindings",
                        "-i", stm32_compile.FIXTURES / f"{chip}.hts",
                        "-o", output,
                    ], cwd=run.ROOT, check=True, capture_output=True,
                        timeout=60)
                    self.assertRegex(
                        output.read_text(encoding="utf-8"),
                        r"(?m)^#define __MR_HT_N_S_INST_S_st_stm32_i2c_NUM"
                        r"\s+[1-9]\d*\s*$")

    def test_vendor_platform_kconfig(self):
        # Run the real configuration checks without installing a platform,
        # fetching SDK headers, generating hardware headers, or compiling C.
        real_run = subprocess.run
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for source in (run.ROOT / "include").rglob("Kconfig"):
                if not source.is_file() or "platform" in source.relative_to(run.ROOT / "include").parts:
                    continue
                dest = root / source.relative_to(run.ROOT)
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source, dest)
            shutil.copyfile(run.ROOT / "Kconfig", root / "Kconfig")
            platform = root / "include/mrX/platform/Kconfig"
            platform.parent.mkdir(parents=True, exist_ok=True)

            def command(cmd, **kwargs):
                if cmd[0] == "gcc" or cmd[2] == "htc":
                    return subprocess.CompletedProcess(cmd, 0, "", "")
                self.assertEqual(cmd[2], "kconfig")
                return real_run([
                    cmd[0], "-B", run.ROOT / "scripts/plugins/kconfig/export.py",
                    root / "Kconfig", cmd[cmd.index("-c") + 1], cmd[cmd.index("-o") + 1],
                ], cwd=root, check=True, timeout=60)

            for target in (*stm32_compile.CHIPS, *vendor_compile.CH32, "zed"):
                with self.subTest(target=target):
                    work = root / target
                    work.mkdir()
                    if target in stm32_compile.CHIPS:
                        implementation = stm32_compile
                        arch = "st/stm32"
                        template = work / f"stm32{target[:2]}xx_hal_conf_template.h"
                        template.write_text(
                            "#define USE_HAL_ETH_REGISTER_CALLBACKS 0U\n"
                            "#define HAL_I2C_MODULE_ENABLED\n"
                            "#define HAL_DMA_MODULE_ENABLED\n",
                            encoding="utf-8")
                        args = (target, "gcc", work, False)
                    else:
                        implementation = vendor_compile
                        arch = "wch/ch32" if target in vendor_compile.CH32 else "xilinx/zynq7000"
                        args = ("gcc", target, work, False)
                    shutil.copyfile(run.ROOT / "arch" / arch / "include/platform/Kconfig", platform)
                    with (patch.object(implementation, "ROOT", root),
                          patch.object(stm32_compile, "sdk_headers", return_value=[work, work]),
                          patch.object(vendor_compile, "checkout_headers", return_value=[]),
                          patch.object(implementation.subprocess, "run", side_effect=command),
                          redirect_stdout(StringIO())):
                        self.assertTrue(implementation.compile_platform(*args))
                    if target in ("f407", "h563", "h743"):
                        hal_config = work / f"stm32{target[:2]}xx_hal_conf.h"
                        text = hal_config.read_text(encoding="utf-8")
                        self.assertIn("#define HAL_I2C_MODULE_ENABLED", text)
                        self.assertIn("#define HAL_DMA_MODULE_ENABLED", text)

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

    def test_consumer_ci_rejects_in_repo_workdir(self):
        with (patch.object(consumer_run, "resolve_cc_env", return_value=("gcc", {})),
              self.assertRaisesRegex(SystemExit, "must be outside repo root")):
            consumer_run.run_consumer_ci(work_dir=consumer_run.ROOT / "build")

    def test_consumer_ci_flow_and_banner_check(self):
        with tempfile.TemporaryDirectory() as directory:
            work_dir = Path(directory) / "ext"
            cmds = []

            def fake_run(cmd, env, cwd, capture=False):
                cmds.append((cmd, cwd, capture))
                if "-Wl,--verbose" in cmd:
                    return subprocess.CompletedProcess(
                        cmd, 0,
                        "hdr\n==========\nSECTIONS { .text : { *(.text) } }\n==========\n",
                        "",
                    )
                if cmd[-2:] == ["--target", "consumer_startup"]:
                    return subprocess.CompletedProcess(cmd, 0, consumer_run.EXPECTED_BANNER + "\n", "")
                return subprocess.CompletedProcess(cmd, 0, "", "")

            with (patch.object(consumer_run, "resolve_cc_env", return_value=("/usr/bin/gcc", {"PATH": ""})),
                  patch.object(consumer_run, "run_cmd", side_effect=fake_run),
                  patch.object(consumer_run, "choose_generator", return_value=[])):
                consumer_run.run_consumer_ci(work_dir=work_dir)

            cli_steps = [
                cmd[2] for cmd, _, _ in cmds
                if len(cmd) > 2 and Path(cmd[1]).name == "scripts"
            ]
            self.assertEqual(cli_steps, ["kconfig", "htc", "sections"])
            cmake_cmds = [cmd for cmd, _, _ in cmds if cmd[0] == "cmake"]
            self.assertEqual(cmake_cmds[0][:5], ["cmake", "-S", str(work_dir / "app"), "-B", str(work_dir / "build")])
            self.assertEqual(cmake_cmds[1], ["cmake", "--build", str(work_dir / "build"), "--parallel"])
            self.assertEqual(cmake_cmds[2], [
                "cmake", "--build", str(work_dir / "build"), "--target", "consumer_startup",
            ])
            self.assertTrue(cmds[-1][2])

    def test_consumer_ci_rejects_missing_banner(self):
        with tempfile.TemporaryDirectory() as directory:
            work_dir = Path(directory) / "ext"

            def fake_run(cmd, env, cwd, capture=False):
                if "-Wl,--verbose" in cmd:
                    return subprocess.CompletedProcess(cmd, 0, "==========\nSECTIONS {}\n==========\n", "")
                if cmd[-2:] == ["--target", "consumer_startup"]:
                    return subprocess.CompletedProcess(cmd, 0, "unexpected output\n", "")
                return subprocess.CompletedProcess(cmd, 0, "", "")

            with (patch.object(consumer_run, "resolve_cc_env", return_value=("/usr/bin/gcc", {"PATH": ""})),
                  patch.object(consumer_run, "run_cmd", side_effect=fake_run),
                  patch.object(consumer_run, "choose_generator", return_value=[]),
                  self.assertRaisesRegex(SystemExit, "startup output")):
                consumer_run.run_consumer_ci(work_dir=work_dir)


if __name__ == "__main__":
    unittest.main()
