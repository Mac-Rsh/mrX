#!/usr/bin/env python3
"""External CMake consumer CI verification for mrX::mrx."""

from __future__ import annotations

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

FIXTURE_DIR = Path(__file__).resolve().parent
ROOT = FIXTURE_DIR.parent.parent
FIXTURE_FILES = (
    "CMakeLists.txt",
    "app.config",
    "board.hts",
    "port.c",
    "main.c",
)
EXPECTED_BANNER = "[consumer] startup ok: init_seq=12"


def run_cmd(cmd: list[str], env: dict[str, str], cwd: Path,
            capture: bool = False) -> subprocess.CompletedProcess[str]:
    """Run a subprocess and fail loudly on non-zero exit."""
    print(f"[consumer-ci] $ {' '.join(cmd)}", flush=True)
    res = subprocess.run(cmd, cwd=str(cwd), env=env, text=True,
                         capture_output=capture, timeout=300)
    if res.returncode != 0:
        if capture:
            if res.stdout:
                print(res.stdout, end="")
            if res.stderr:
                print(res.stderr, end="", file=sys.stderr)
        raise SystemExit(res.returncode)
    return res


def resolve_cc_env(cc_arg: str | None) -> tuple[str, dict[str, str]]:
    """Discover a native compiler with matching runtime libraries."""
    from ci.toolchain import ToolchainError, discover

    try:
        toolchain = discover("native", cc_arg)
    except ToolchainError as exc:
        raise SystemExit(f"[consumer-ci] ERROR: {exc}") from exc
    return toolchain.compiler, toolchain.env


def export_default_ld_script(cc_path: str, out_lds: Path, tmp_dir: Path,
                             env: dict[str, str], cwd: Path) -> None:
    """Extract the compiler's default GNU ld linker script for sections injection."""
    probe_c = tmp_dir / "ld_probe.c"
    probe_out = tmp_dir / ("ld_probe.exe" if os.name == "nt" else "ld_probe")
    probe_c.write_text("int main(void) { return 0; }\n", encoding="utf-8")
    res = run_cmd(
        [cc_path, "-Wl,--verbose", str(probe_c), "-o", str(probe_out)],
        env=env, cwd=cwd, capture=True,
    )
    lines = res.stdout.splitlines()
    seps = [idx for idx, line in enumerate(lines) if
            line.startswith("==========")]
    if len(seps) < 2:
        raise SystemExit(
            "[consumer-ci] ERROR: failed to parse linker script from '-Wl,--verbose'")
    out_lds.parent.mkdir(parents=True, exist_ok=True)
    out_lds.write_text("\n".join(lines[seps[0] + 1: seps[1]]) + "\n",
                       encoding="utf-8")


def choose_generator(requested: str | None, env: dict[str, str]) -> list[str]:
    """Select an explicit CMake generator or auto-detect on Windows."""
    if requested:
        return ["-G", requested]
    if os.name == "nt":
        if shutil.which("ninja", path=env["PATH"]):
            return ["-G", "Ninja"]
        if shutil.which("mingw32-make", path=env["PATH"]):
            return ["-G", "MinGW Makefiles"]
    return []


def run_consumer_ci(cc_arg: str = "gcc", generator: str | None = None,
                    work_dir: Path | None = None, jobs: int | None = None) -> None:
    """Run pre-build codegen, CMake configure/build/link, and startup outside ROOT."""
    cc_path, env = resolve_cc_env(cc_arg)
    temp_ctx = None
    if work_dir is None:
        temp_ctx = tempfile.TemporaryDirectory(prefix="mrx-consumer-")
        base_dir = Path(temp_ctx.name).resolve()
    else:
        base_dir = work_dir.resolve()
        base_dir.mkdir(parents=True, exist_ok=True)

    try:
        if base_dir.is_relative_to(ROOT.resolve()):
            raise SystemExit(
                f"[consumer-ci] ERROR: work_dir '{base_dir}' must be outside repo root '{ROOT}'"
            )

        app_dir = base_dir / "app"
        gen_dir = base_dir / "gen"
        gen_inc = gen_dir / "include"
        build_dir = base_dir / "build"
        tmp_dir = base_dir / "tmp"
        for directory in (app_dir, gen_inc, build_dir, tmp_dir):
            directory.mkdir(parents=True, exist_ok=True)
        env["TMP"] = str(tmp_dir)
        env["TEMP"] = str(tmp_dir)

        for name in FIXTURE_FILES:
            shutil.copyfile(FIXTURE_DIR / name, app_dir / name)

        cli = [sys.executable, str(ROOT / "scripts")]

        # 1. Kconfig (must precede CMake configure)
        run_cmd([
            *cli, "kconfig", "--no-ui",
            "-k", str(ROOT / "Kconfig"),
            "-c", str(app_dir / "app.config"),
            "-o", str(gen_inc / "mrX" / "mr_config.h"),
        ], env=env, cwd=app_dir)

        # 2. HTC (required when MR_USE_DRIVER=y)
        run_cmd([
            *cli, "htc",
            "-i", str(app_dir / "board.hts"),
            "-o", str(gen_inc / "mrX" / "mr_hardgen.h"),
            "--no-cpp",
        ], env=env, cwd=app_dir)

        # 3. GNU ld linker script + sections injection
        lds_path = gen_dir / "consumer.lds"
        export_default_ld_script(cc_path, lds_path, tmp_dir, env, app_dir)
        run_cmd([
            *cli, "sections",
            "-i", str(lds_path),
            "-c", str(ROOT / "sections.toml"),
        ], env=env, cwd=app_dir)

        # 4. Configure external consumer CMake project
        gen_flags = choose_generator(generator, env)
        run_cmd([
            "cmake",
            "-S", str(app_dir),
            "-B", str(build_dir),
            *gen_flags,
            f"-DCMAKE_C_COMPILER={Path(cc_path).as_posix()}",
            f"-DMRX_SOURCE_DIR={ROOT.as_posix()}",
            f"-DMRX_GENERATED_DIR={gen_dir.as_posix()}",
            f"-DMRX_LINKER_SCRIPT={lds_path.as_posix()}",
        ], env=env, cwd=app_dir)

        # 5. Compile & link
        parallel = ["--parallel", str(jobs)] if jobs else ["--parallel"]
        run_cmd(["cmake", "--build", str(build_dir), *parallel],
                env=env, cwd=app_dir)

        # 6. Let CMake run the executable for the selected build configuration.
        res = run_cmd([
            "cmake", "--build", str(build_dir), "--target", "consumer_startup",
            *(parallel if jobs else []),
        ], env=env, cwd=app_dir, capture=True)
        print(res.stdout, end="")
        if EXPECTED_BANNER not in res.stdout:
            raise SystemExit(
                f"[consumer-ci] ERROR: expected '{EXPECTED_BANNER}' in startup output"
            )
    finally:
        if temp_ctx is not None:
            temp_ctx.cleanup()


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    from ci.build import add_jobs_argument

    parser = argparse.ArgumentParser(
        description="Verify out-of-repo CMake consumption of mrX::mrx"
    )
    add_jobs_argument(parser)
    parser.add_argument("--cc", help="C compiler executable")
    parser.add_argument("--generator", default=None,
                        help="CMake generator name")
    parser.add_argument("--work-dir", type=Path, default=None,
                        help="External working directory outside repo root")
    return parser.parse_args(argv)


def _run_job(argv: list[str]) -> int:
    """Verify CMake consumption from the private source snapshot."""
    args = parse_args(argv)
    run_consumer_ci(cc_arg=args.cc, generator=args.generator,
                    work_dir=args.work_dir, jobs=args.jobs)
    return 0


def main(argv: list[str] | None = None) -> int:
    """Keep consumer source and build state independent of other CI jobs."""
    from ci.workspace import (
        exclusive_output, invoke_job, isolated_workspace,
        resolve_output_dir, validate_output_contents,
    )

    argv = list(sys.argv[1:] if argv is None else argv)
    args = parse_args(argv)
    from ci.install import cached_env
    from ci.toolchain import ToolchainError, requested_compiler, suppress_windows_dialogs

    suppress_windows_dialogs()
    env = cached_env(ROOT, dict(os.environ))
    try:
        cc = requested_compiler("native", args.cc, env)
    except ToolchainError as exc:
        raise SystemExit(f"[consumer-ci] ERROR: {exc}") from None
    if cc:
        argv.extend(("--cc", cc))
    if args.work_dir is None:
        with isolated_workspace(ROOT) as workspace:
            return invoke_job(workspace, "ci.consumer.run", argv, env=env)

    work_dir = resolve_output_dir(ROOT, args.work_dir, external_only=True)
    validate_output_contents(ROOT, work_dir)
    argv.extend(("--work-dir", str(work_dir)))
    # Keep source paths valid for a retained external CMake build.
    with exclusive_output(work_dir), isolated_workspace(
            ROOT, parent=work_dir, keep=True,
    ) as workspace:
        return invoke_job(workspace, "ci.consumer.run", argv, env=env)


if __name__ == "__main__":
    sys.path.insert(0, str(ROOT))
    raise SystemExit(main())
