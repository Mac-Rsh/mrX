"""Regression tests for independent CI source and output workspaces."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from ci import run, workspace
from ci.consumer import run as consumer_run
from ci.platforms import compile as vendor_compile
from ci.platforms.stm32 import compile as stm32_compile


class CIWorkspaceTests(unittest.TestCase):
    """Exercise workspace isolation without compiling or fetching SDKs."""

    @staticmethod
    def _write(root: Path, relative: str, content: str) -> Path:
        """Create a fixture file in a temporary checkout."""
        path = root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")
        return path

    def _checkout(self, root: Path) -> None:
        """Create a Git index with a modified and a deleted source file."""
        root.mkdir()
        subprocess.run(["git", "init", "--quiet", str(root)],
                       check=True, capture_output=True)
        self._write(root, ".gitignore", "build/\nignored.txt\n")
        source = self._write(root, "kernel/main.c", "indexed version")
        deleted = self._write(root, "kernel/deleted.c", "deleted version")
        subprocess.run(["git", "-C", str(root), "add", "."],
                       check=True, capture_output=True)
        source.write_text("working tree version", encoding="utf-8")
        deleted.unlink()
        self._write(root, "kernel/new.c", "untracked version")
        self._write(root, "ignored.txt", "ignored")
        self._write(root, "platform/foreign.c", "original platform")
        self._write(root, ".platform/manifest.json", "original state")
        self._write(root, "include/mrX/platform/header.h", "original header")
        self._write(root, "include/mrX/mr_config.h", "generated config")
        self._write(root, "include/mrX/mr_hardgen.h", "generated hardware")

    def test_snapshots_use_live_sources_and_exclude_outputs(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "checkout"
            self._checkout(root)
            output = root / "custom-output"
            with workspace.exclusive_output(output):
                self._write(output, "nested/result.txt", "other job")
                with workspace.isolated_workspace(root) as first:
                    with workspace.isolated_workspace(root) as second:
                        self.assertNotEqual(first, second)
                        for snapshot in (first, second):
                            self.assertEqual(
                                (snapshot / "kernel/main.c").read_text(
                                    encoding="utf-8"), "working tree version")
                            self.assertEqual(
                                (snapshot / "kernel/new.c").read_text(
                                    encoding="utf-8"), "untracked version")
                            for name in (
                                ".git", "kernel/deleted.c", "ignored.txt",
                                "platform", ".platform",
                                "include/mrX/platform",
                                "include/mrX/mr_config.h",
                                "include/mrX/mr_hardgen.h", "custom-output",
                            ):
                                self.assertFalse((snapshot / name).exists())
                        self._write(first, "platform/private.c", "job A")
                        self._write(second, "platform/private.c", "job B")
                        self.assertEqual(
                            (first / "platform/private.c").read_text(
                                encoding="utf-8"), "job A")
                    self.assertFalse(second.exists())
                self.assertFalse(first.exists())
            self.assertEqual(
                (root / "platform/foreign.c").read_text(encoding="utf-8"),
                "original platform")
            self.assertEqual(
                (output / "nested/result.txt").read_text(encoding="utf-8"),
                "other job")

    def test_workspace_cleanup_after_failure_and_keep_option(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "checkout"
            self._checkout(root)
            with self.assertRaisesRegex(RuntimeError, "job failed"):
                with workspace.isolated_workspace(root) as failed:
                    raise RuntimeError("job failed")
            self.assertFalse(failed.exists())
            with workspace.isolated_workspace(
                root, parent=Path(directory), keep=True,
            ) as retained:
                self._write(retained, "platform/private.c", "retained")
            self.assertTrue((retained / "platform/private.c").is_file())

    def test_output_lock_is_cross_process_and_reusable(self) -> None:
        command = [
            sys.executable, "-B", "-c",
            "from pathlib import Path; from ci.workspace import "
            "exclusive_output; import sys\n"
            "with exclusive_output(Path(sys.argv[1])): pass",
        ]
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "output"
            other = Path(directory) / "other"
            with workspace.exclusive_output(output):
                blocked = subprocess.run(
                    [*command, str(output)], cwd=run.ROOT,
                    capture_output=True, text=True, timeout=10,
                )
                self.assertNotEqual(blocked.returncode, 0)
                self.assertIn("already in use", blocked.stderr)
                independent = subprocess.run(
                    [*command, str(other)], cwd=run.ROOT,
                    capture_output=True, text=True, timeout=10,
                )
                self.assertEqual(independent.returncode, 0,
                                 independent.stderr)
            reopened = subprocess.run(
                [*command, str(output)], cwd=run.ROOT,
                capture_output=True, text=True, timeout=10,
            )
            self.assertEqual(reopened.returncode, 0, reopened.stderr)

    def test_runner_allocates_unique_outputs_and_copies_preset(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "checkout"
            self._checkout(root)
            preset = self._write(Path(directory), "custom.config", "preset")
            outputs: list[Path] = []
            snapshots: list[Path] = []

            def invoke(snapshot: Path, module: str,
                       arguments: list[str], env=None) -> int:
                self.assertEqual(module, "ci.run")
                args = run.parse_args(arguments)
                output = Path(args.build_dir)
                self.assertTrue(Path(args.config).is_relative_to(snapshot))
                self.assertEqual(
                    Path(args.config).read_text(encoding="utf-8"), "preset")
                self.assertFalse((snapshot / "platform").exists())
                self._write(snapshot, "platform/private.c", "job platform")
                self._write(output, "result.txt", "job output")
                outputs.append(output)
                snapshots.append(snapshot)
                return 7 if len(outputs) == 1 else 0

            with (patch.object(run, "ROOT", root),
                  patch.object(workspace, "invoke_job", side_effect=invoke)):
                argv = ["--skip-scripts", "--config", str(preset)]
                self.assertEqual(run.main(argv), 7)
                self.assertEqual(run.main(argv), 0)

            self.assertNotEqual(outputs[0], outputs[1])
            for output in outputs:
                self.assertTrue((output / "result.txt").is_file())
            for snapshot in snapshots:
                self.assertFalse(snapshot.exists())
            self.assertEqual(
                (root / "platform/foreign.c").read_text(encoding="utf-8"),
                "original platform")

    def test_rejects_source_outputs_before_any_writes(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "checkout"
            self._checkout(root)
            source = self._write(root, "ci/coverage/tracked.txt", "keep")
            subprocess.run(["git", "-C", str(root), "add", "ci"],
                           check=True, capture_output=True)
            with (patch.object(run, "ROOT", root),
                  patch.object(workspace, "invoke_job") as invoke):
                for path in (".", "..", "ci", "kernel/new-output",
                             "include", ".git", "build",
                             "build/../ci", str(root.parent)):
                    with self.subTest(path=path), self.assertRaisesRegex(
                            SystemExit, "output directory"):
                        run.main(["--skip-scripts", "--coverage",
                                  "--build-dir", path])
                invoke.assert_not_called()
            self.assertEqual(source.read_text(encoding="utf-8"), "keep")
            self.assertFalse((root / "ci/.ci-output.lock").exists())
            self.assertFalse((root / "kernel/new-output").exists())
            self.assertFalse((root / "build").exists())

    def test_output_directory_policy(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory).resolve()
            root = base / "checkout"
            self._checkout(root)
            internal = root / "build/ci/job"
            self._write(internal, "sanitizer.log", "existing log")
            external = base / "external"
            for output in (internal, external):
                self.assertEqual(
                    workspace.resolve_output_dir(root, output), output)
                workspace.validate_output_contents(root, output)
            self.assertFalse(external.exists())
            external.mkdir()
            workspace.validate_output_contents(root, external)
            with workspace.exclusive_output(external):
                self._write(external, "result.txt", "existing build")
            workspace.validate_output_contents(root, external)

            unrelated = base / "unrelated"
            self._write(unrelated, "coverage/important.txt", "keep")
            with self.assertRaisesRegex(SystemExit, "not empty"):
                workspace.validate_output_contents(root, unrelated)
            self.assertFalse((unrelated / ".ci-output.lock").exists())
            with self.assertRaisesRegex(SystemExit, "unsafe output"):
                workspace.resolve_output_dir(
                    root, internal, external_only=True)

    def test_rejects_linked_outputs_before_cleanup(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "checkout"
            self._checkout(root)
            source = root / "kernel/main.c"
            output = root / "build/linked"
            output.mkdir(parents=True)
            try:
                os.link(source, output / "coverage.xml")
            except OSError as exc:
                self.skipTest(f"Hard links unavailable: {exc}")
            with (patch.object(run, "ROOT", root),
                  patch.object(workspace, "invoke_job") as invoke,
                  self.assertRaisesRegex(SystemExit, "unsafe output entry")):
                run.main(["--skip-scripts", "--coverage",
                          "--build-dir", str(output)])
            invoke.assert_not_called()
            self.assertEqual(source.read_text(encoding="utf-8"),
                             "working tree version")
            self.assertTrue((output / "coverage.xml").is_file())
            self.assertFalse((output / ".ci-output.lock").exists())

    def test_consumer_rejects_unrelated_external_output(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            root = base / "checkout"
            self._checkout(root)
            output = base / "unrelated"
            sentinel = self._write(output, "app/main.c", "keep")
            with (patch.object(consumer_run, "ROOT", root),
                  patch.object(workspace, "invoke_job") as invoke,
                  self.assertRaisesRegex(SystemExit, "not empty")):
                consumer_run.main(["--work-dir", str(output)])
            invoke.assert_not_called()
            self.assertEqual(sentinel.read_text(encoding="utf-8"), "keep")
            self.assertFalse((output / ".ci-output.lock").exists())

    def test_vendor_jobs_install_platform_inside_workspace(self) -> None:
        for implementation, target, manifest in (
            (stm32_compile, "h563", "arch/st/stm32/install.toml"),
            (vendor_compile, "ch32v003", "arch/wch/ch32/install.toml"),
            (vendor_compile, "zed", "arch/xilinx/zynq7000/install.toml"),
        ):
            with self.subTest(target=target), tempfile.TemporaryDirectory() as d:
                root = Path(d)
                with (patch.object(implementation, "ROOT", root),
                      patch.object(implementation.subprocess, "run") as cmd,
                      patch.object(implementation, "compile_platform",
                                   return_value=True) as compile_platform):
                    self.assertEqual(implementation._run_job([target]), 0)
                cmd.assert_called_once_with(
                    [sys.executable, "scripts", "platform", "install",
                     "-i", manifest], cwd=root, check=True, timeout=60,
                )
                compile_platform.assert_called_once()


if __name__ == "__main__":
    unittest.main()
