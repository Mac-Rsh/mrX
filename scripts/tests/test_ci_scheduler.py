"""Regression tests for local CI matrix and isolated toolchain selection."""

from contextlib import redirect_stderr, redirect_stdout
import hashlib
from io import BytesIO, StringIO
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

from ci import install, scheduler, toolchain


ROOT = Path(__file__).resolve().parents[2]


class ToolchainTests(unittest.TestCase):
    def test_target_detection(self):
        for profile, machine in (
            ("win64", "x86_64-w64-mingw32"),
            ("win32", "i686-w64-mingw32"),
            ("sanitize", "x86_64-w64-windows-gnu"),
            ("arm-none-eabi", "arm-none-eabi"),
            ("riscv32", "riscv64-unknown-elf"),
            ("ch32", "riscv-none-elf"),
        ):
            self.assertTrue(toolchain.compiler_matches(machine, profile))
        self.assertFalse(toolchain.compiler_matches("x86_64-pc-linux-gnu", "win64"))
        self.assertFalse(toolchain.compiler_matches("riscv-none-elf", "riscv32"))

    def test_explicit_and_environment_override_are_strict(self):
        env = {"PATH": "", "MRX_CC_WIN32": "custom-gcc"}
        with patch.object(toolchain.shutil, "which", return_value=None) as which:
            self.assertEqual(toolchain.candidates("win32", None, env), [])
            which.assert_called_once_with("custom-gcc", path="")
        with patch.object(toolchain.shutil, "which", return_value="override.exe"):
            self.assertEqual(
                toolchain.candidates("win32", "override", env),
                [str(Path("override.exe").resolve())])

    def test_requested_compiler_is_resolved_before_snapshot(self):
        env = {"PATH": "", "MRX_CC_WIN32": "relative/gcc"}
        with patch.object(toolchain.shutil, "which", return_value="relative/gcc"):
            self.assertEqual(toolchain.requested_compiler("win32", None, env),
                             str(Path("relative/gcc").resolve()))
        with patch.object(toolchain.shutil, "which", return_value=None):
            with self.assertRaisesRegex(toolchain.ToolchainError, "requested compiler"):
                toolchain.requested_compiler("win32", "missing", env)

    def test_discover_tries_next_candidate(self):
        with (patch.object(toolchain, "suppress_windows_dialogs"),
              patch.object(toolchain, "candidates", return_value=["bad", "good"]),
              patch.object(toolchain, "isolated_env", return_value={"PATH": "selected"}),
              patch.object(toolchain, "_validate", side_effect=[
                  toolchain.ToolchainError("wrong target"), ("i686-w64-mingw32", "ld")
              ])):
            found = toolchain.discover("win32", base={})
            self.assertEqual(found.compiler, "good")
            self.assertEqual(found.linker, "ld")
            self.assertEqual(found.env["PATH"], "selected")
        with (patch.object(toolchain, "suppress_windows_dialogs"),
              patch.object(toolchain, "candidates", return_value=[]),
              self.assertRaisesRegex(toolchain.ToolchainError, "MRX_CC_WIN32")):
            toolchain.discover("win32", base={})

    def test_isolated_env_removes_overrides_and_conflicting_bins(self):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            compiler = base / "compiler/bin/gcc.exe"
            foreign = base / "other/bin"
            utility = base / "git/cmd"
            for path in (compiler.parent, foreign, utility):
                path.mkdir(parents=True)
            (foreign / "libwinpthread-1.dll").touch()
            env = {"PATH": os.pathsep.join(map(str, [foreign, utility])),
                   "COMPILER_PATH": "foreign", "CPATH": "foreign"}
            # Patch the policy, not os.name (pathlib is platform-sensitive).
            result = toolchain.isolated_env(str(compiler), env)
            self.assertEqual(result["PATH"].split(os.pathsep)[0],
                             str(compiler.parent.resolve()))
            self.assertIn(str(utility.resolve()), result["PATH"])
            if os.name == "nt":
                self.assertNotIn(str(foreign.resolve()),
                                 result["PATH"].split(os.pathsep))
            self.assertNotIn("COMPILER_PATH", result)
            self.assertNotIn("CPATH", result)
            self.assertIn("CPATH", env)

    def test_probe_error_contains_loader_status(self):
        with patch.object(toolchain.subprocess, "run", return_value=
                          subprocess.CompletedProcess([], 0xC000007B, "", "")):
            with self.assertRaisesRegex(toolchain.ToolchainError, "architecture mismatch"):
                toolchain._probe(["gcc"], {}, Path("."))
        self.assertIn("DLL not found", toolchain.exit_description(-1073741515))
        self.assertEqual(toolchain.exit_description(1), "1")

    def test_validate_host_and_cross_commands(self):
        for profile, machine in (
            ("win32", "i686-w64-mingw32"),
            ("arm-none-eabi", "arm-none-eabi"),
            ("ch32", "riscv-none-elf"),
        ):
            commands = []

            def probe(command, env, cwd):
                commands.append(command)
                if "-dumpmachine" in command:
                    return machine
                if "-print-prog-name=ld" in command:
                    return "ld"
                return ""

            with (patch.object(toolchain, "_probe", side_effect=probe),
                  patch.object(toolchain.shutil, "which", return_value="ld")):
                toolchain._validate("gcc", profile, {"PATH": ""},
                                    pthread=True, require_linker=True)
            if profile == "win32":
                self.assertTrue(any("-lpthread" in cmd for cmd in commands))
                self.assertTrue(commands[-1][0].endswith("probe.exe"))
            elif profile == "arm-none-eabi":
                self.assertIn("-lgcc", commands[-1])
            else:
                self.assertEqual(sum("-Werror=attributes" in c for c in commands), 3)


class InstallTests(unittest.TestCase):
    @staticmethod
    def archive(filename: str) -> bytes:
        stream = BytesIO()
        with zipfile.ZipFile(stream, "w") as zf:
            zf.writestr(filename, b"example compiler")
        return stream.getvalue()

    def test_archive_hash_and_reuse(self):
        binary = "riscv-none-elf-gcc" + (".exe" if os.name == "nt" else "")
        data = self.archive("bundle/bin/" + binary)
        rule = {"url": "https://example.invalid/archive.zip",
                "directory": "toolchain", "sha256": hashlib.sha256(data).hexdigest()}
        with tempfile.TemporaryDirectory() as directory:
            cache = Path(directory) / "cache"
            stages = []
            with (patch.object(install, "urlopen", return_value=BytesIO(data)) as download,
                  redirect_stdout(StringIO()) as output):
                first = install._wch_archive(cache, rule, stages.append)
                second = install._wch_archive(cache, rule, stages.append)
            self.assertEqual(stages, [
                "Downloading toolchain.zip", "Verifying WCH toolchain SHA-256",
                "Extracting WCH toolchain", "WCH toolchain installed",
                "Using cached WCH toolchain toolchain",
            ])
            self.assertEqual(output.getvalue().splitlines(),
                             [f"-- {stage}" for stage in stages])
            self.assertEqual(first, second)
            self.assertEqual((first / binary).read_bytes(), b"example compiler")
            download.assert_called_once()

    def test_install_command_keeps_verbose_output_in_log(self):
        with tempfile.TemporaryDirectory() as directory:
            logs = Path(directory) / "logs"
            stages = []
            with redirect_stdout(StringIO()) as output:
                install._command(
                    [sys.executable, "-c", "print('package details')"],
                    dict(os.environ), logs, "Installing test package", stages.append)
            log, = logs.glob("*.log")
            self.assertIn("package details", log.read_text(encoding="utf-8"))
            self.assertNotIn("package details", output.getvalue())
            self.assertEqual(stages, ["Installing test package",
                                      "Installing test package - done"])
            self.assertTrue(all(line.startswith("-- ")
                                for line in output.getvalue().splitlines()))
            with redirect_stdout(StringIO()), self.assertRaisesRegex(
                    toolchain.ToolchainError, "see .*install-"):
                install._command(
                    [sys.executable, "-c", "raise SystemExit(3)"],
                    dict(os.environ), logs, "Installing test package")

    def test_archive_rejects_bad_digest_and_traversal(self):
        for filename, digest_ok, message in (
            ("bundle/bin/gcc", False, "SHA256"),
            ("../escape", True, "unsafe"),
        ):
            data = self.archive(filename)
            digest = hashlib.sha256(data).hexdigest() if digest_ok else "0" * 64
            rule = {"url": "https://example.invalid/archive.zip",
                    "directory": "toolchain", "sha256": digest}
            with tempfile.TemporaryDirectory() as directory:
                cache = Path(directory) / "cache"
                with (patch.object(install, "urlopen", return_value=BytesIO(data)),
                      self.assertRaisesRegex(toolchain.ToolchainError, message)):
                    install._wch_archive(cache, rule)
                self.assertFalse((cache / "toolchain").exists())

    def test_cached_python_env_does_not_reintroduce_compiler_bin(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for file in ("scripts/requirements.txt", "ci/constraints.txt",
                         "ci/toolchains.toml"):
                path = root / file
                path.parent.mkdir(exist_ok=True, parents=True)
                path.write_text("", encoding="utf-8")
            deps = install._python_cache(root)
            deps.mkdir(parents=True)
            wch = root / "build/ci/toolchains/wch/bin"
            wch.mkdir(parents=True)
            base = {"PATH": "isolated"}
            with patch.object(install, "_wch_rule", return_value={"directory": "wch"}):
                self.assertEqual(install.python_env(root, base)["PATH"], "isolated")
                found = install.cached_env(root, base)
                self.assertEqual(found["PATH"], os.pathsep.join(("isolated", str(wch))))
                self.assertEqual(install.cached_env(root, found), found)
                self.assertEqual(found["PYTHONPATH"], str(deps))
            self.assertEqual(base, {"PATH": "isolated"})

    def test_private_python_install_is_reused(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for file in ("scripts/requirements.txt", "ci/constraints.txt",
                         "ci/toolchains.toml"):
                path = root / file
                path.parent.mkdir(exist_ok=True, parents=True)
                path.write_text("", encoding="utf-8")

            def install_fake(command, env, *args):
                target = Path(command[command.index("--target") + 1])
                target.mkdir()
                (target / "sample.py").touch()

            with patch.object(install, "_command", side_effect=install_fake) as call:
                first = install.install_python(root, {})
                second = install.install_python(root, {})
            self.assertEqual(first["PYTHONPATH"], second["PYTHONPATH"])
            self.assertTrue((Path(first["PYTHONPATH"]) / "sample.py").is_file())
            call.assert_called_once()


class SchedulerTests(unittest.TestCase):
    def test_matrix_and_cli_modes(self):
        jobs = scheduler.matrix()
        self.assertEqual(len(jobs), 18)
        self.assertEqual(len({job.name for job in jobs}), 18)
        self.assertTrue(scheduler.is_suite_command([]))
        self.assertTrue(scheduler.is_suite_command(["--parallel=3"]))
        self.assertFalse(scheduler.is_suite_command(["--target", "win64"]))
        self.assertFalse(scheduler.is_suite_command(["--only-scripts"]))
        args = scheduler.parse_args(["--upstream-sdk", "--parallel", "2"])
        job = next(j for j in jobs if j.name == "f103")
        self.assertIn("--upstream-sdk", scheduler.command_for(job, args, "gcc"))
        with redirect_stderr(StringIO()), self.assertRaises(SystemExit):
            scheduler.parse_args(["--check", "--install-missing"])
        with redirect_stdout(StringIO()) as output:
            self.assertEqual(scheduler.main(ROOT, ["--list"]), 0)
        self.assertIn("cmake-consumer", output.getvalue())

    def test_build_worker_budget(self):
        for options, expected in (([], "3"), (["-j", "10"], "10")):
            args = scheduler.parse_args(["--parallel", "4", *options])
            with patch.object(os, "cpu_count", return_value=12):
                for job in scheduler.matrix():
                    command = scheduler.command_for(job, args)
                    if job.name == "scripts":
                        self.assertNotIn("--jobs", command)
                    else:
                        self.assertEqual(command[command.index("--jobs") + 1],
                                         expected, job.name)

    def test_preflight_reuses_success_until_python_install(self):
        jobs = {job.name: job for job in scheduler.matrix()}
        selected = [jobs[name] for name in ("f103", "f407", "scripts", "h563")]
        found = toolchain.Toolchain("gcc", None, "arm-none-eabi", {"PATH": ""})
        with (patch.object(scheduler, "cached_env", return_value={}),
              patch.object(scheduler, "prerequisites", side_effect=[
                  None, scheduler.PythonDependenciesMissing("coverage"), None, None,
              ]) as check,
              patch.object(scheduler, "install_python", return_value={"PYTHONPATH": "deps"}),
              patch.object(toolchain, "discover", return_value=found)):
            ready, blocked, _ = scheduler.prepare(
                ROOT, selected, scheduler.parse_args(["--install-missing"]))
        self.assertFalse(blocked)
        self.assertEqual(len(ready), 4)
        self.assertEqual([("coverage" in call.args[0], call.args[1].get("PYTHONPATH"))
                          for call in check.call_args_list],
                         [(False, None), (True, None), (True, "deps"), (False, "deps")])

    def test_prepare_reuses_profile_and_never_installs_without_permission(self):
        jobs = [j for j in scheduler.matrix()
                if j.name in ("arm-none-eabi-full", "f407")]
        found = toolchain.Toolchain("gcc", None, "arm-none-eabi", {"PATH": ""})
        for enabled in (False, True):
            args = scheduler.parse_args(["--install-missing"] if enabled else [])
            side_effect = [toolchain.ToolchainError("missing"), found] if enabled else [
                toolchain.ToolchainError("missing")]
            with (patch.object(scheduler, "cached_env", return_value={}),
                  patch.object(scheduler, "prerequisites"),
                  patch.object(toolchain, "discover", side_effect=side_effect) as discover,
                  patch.object(scheduler, "install", return_value={}) as provision):
                ready, blocked, skipped = scheduler.prepare(ROOT, jobs, args)
            self.assertEqual(skipped, {})
            self.assertEqual(len(ready), 2 if enabled else 0)
            self.assertEqual(len(blocked), 0 if enabled else 2)
            self.assertEqual(provision.call_count, int(enabled))
            self.assertEqual(discover.call_count, 2 if enabled else 1)

    def test_install_stage_reaches_preflight_heartbeat(self):
        job = next(j for j in scheduler.matrix() if j.name == "ch32v003")
        found = toolchain.Toolchain("gcc", None, "riscv-none-elf", {"PATH": ""})
        stages = []

        def provision(root, profile, env, *, on_status):
            on_status("Downloading WCH toolchain")
            on_status("Extracting WCH toolchain")
            return env

        with (patch.object(scheduler, "cached_env", return_value={}),
              patch.object(scheduler, "prerequisites"),
              patch.object(toolchain, "discover", side_effect=[
                  toolchain.ToolchainError("missing"), found]),
              patch.object(scheduler, "install", side_effect=provision)):
            ready, blocked, _ = scheduler.prepare(
                ROOT, [job], scheduler.parse_args(["--install-missing"]), stages.append)
        self.assertEqual(ready, {job.name: found})
        self.assertEqual(blocked, {})
        self.assertEqual(stages, [
            "Checking ch32v003", "ch32v003: Downloading WCH toolchain",
            "ch32v003: Extracting WCH toolchain", "Validating ch32 toolchain",
        ])

    def test_locked_install_cache_blocks_shared_profile(self):
        jobs = [j for j in scheduler.matrix() if j.profile == "ch32"]
        with (patch.object(scheduler, "cached_env", return_value={}),
              patch.object(scheduler, "prerequisites"),
              patch.object(toolchain, "discover",
                           side_effect=toolchain.ToolchainError("missing")),
              patch.object(scheduler, "install", side_effect=SystemExit(
                  "[ci] ERROR: build directory is already in use")) as provision):
            ready, blocked, skipped = scheduler.prepare(
                ROOT, jobs, scheduler.parse_args(["--install-missing"]))
        self.assertEqual(ready, {})
        self.assertEqual(skipped, {})
        self.assertEqual(len(blocked), 3)
        self.assertTrue(all(reason == "ERROR: build directory is already in use"
                            for reason in blocked.values()))
        provision.assert_called_once()

    def test_job_dependency_failure_does_not_poison_shared_profile(self):
        jobs = [j for j in scheduler.matrix()
                if j.name in ("arm-none-eabi-full", "f407")]
        found = toolchain.Toolchain("gcc", None, "arm-none-eabi", {"PATH": ""})
        with (patch.object(scheduler, "cached_env", return_value={}),
              patch.object(scheduler, "prerequisites", side_effect=[
                  subprocess.TimeoutExpired("python", 30), None]),
              patch.object(toolchain, "discover", return_value=found) as discover):
            ready, blocked, _ = scheduler.prepare(ROOT, jobs, scheduler.parse_args([]))
        self.assertIn(jobs[0].name, blocked)
        self.assertIn(jobs[1].name, ready)
        discover.assert_called_once()

    def test_prepare_can_install_python_dependencies(self):
        job = scheduler.matrix()[0]
        args = scheduler.parse_args(["--install-missing"])
        with (patch.object(scheduler, "cached_env", return_value={}),
              patch.object(scheduler, "prerequisites", side_effect=[
                  scheduler.PythonDependenciesMissing("missing"), None]),
              patch.object(scheduler, "install_python", return_value={}) as provision):
            ready, blocked, _ = scheduler.prepare(ROOT, [job], args)
        self.assertEqual(ready, {"scripts": None})
        self.assertEqual(blocked, {})
        provision.assert_called_once()

    def test_fail_fast_and_continue(self):
        jobs = scheduler.matrix()[:3]
        for fail_fast in (False, True):
            seen = []

            def worker(job):
                seen.append(job.name)
                return 1 if job == jobs[0] else 0

            result = scheduler.execute(jobs, worker, 1, fail_fast)
            self.assertEqual(result[jobs[0].name], 1)
            self.assertEqual(len(seen), 1 if fail_fast else 3)
            self.assertEqual(result[jobs[-1].name], None if fail_fast else 0)

    def test_summary_and_exit_status_for_blocked_jobs(self):
        job = scheduler.matrix()[0]
        with (patch.object(scheduler, "prepare", return_value=({}, {job.name: "missing"}, {})),
              redirect_stdout(StringIO()) as output):
            self.assertEqual(scheduler.main(ROOT, ["--check", "--job", job.name]), 1)
        self.assertIn("BLOCKED scripts", output.getvalue())


if __name__ == "__main__":
    unittest.main()
