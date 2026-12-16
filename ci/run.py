#!/usr/bin/env python3
"""mrX local & CI multi-target test and cross-compilation runner."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
SANITIZERS = "-fsanitize=address,undefined"


@dataclass(frozen=True)
class TargetSpec:
    """Build and execution configuration for one CI target."""

    name: str
    default_cc: str
    default_config: str
    platform_toml: str | None
    baremetal: bool
    cflags: tuple[str, ...]
    ldflags: tuple[str, ...]
    output_name: str
    run_tests: bool
    size_tool: str | None = None


TARGETS: dict[str, TargetSpec] = {
    "win64": TargetSpec(
        name="win64",
        default_cc="gcc",
        default_config="ci/win/configs/test.config",
        platform_toml="arch/win/install.toml",
        baremetal=False,
        cflags=("-g", "-Wall", "-Wextra", "-Wno-unused-parameter"),
        ldflags=("-lws2_32",),
        output_name="mrx_ci_test.exe",
        run_tests=True,
    ),
    "win32": TargetSpec(
        name="win32",
        default_cc="gcc",
        default_config="ci/win/configs/win32.config",
        platform_toml="arch/win/install.toml",
        baremetal=False,
        cflags=("-g", "-Wall", "-Wextra", "-Wno-unused-parameter"),
        ldflags=("-lws2_32",),
        output_name="mrx_ci_test.exe",
        run_tests=True,
    ),
    "arm-none-eabi": TargetSpec(
        name="arm-none-eabi",
        default_cc="arm-none-eabi-gcc",
        default_config="ci/baremetal/configs/test.config",
        platform_toml=None,
        baremetal=True,
        cflags=("-mcpu=cortex-m4", "-mthumb", "-mfloat-abi=soft", "-Os", "-g",
                "-ffreestanding", "-ffunction-sections", "-fdata-sections",
                "-Wall", "-Wextra", "-Wno-sign-compare",
                "-Wno-unused-parameter"),
        ldflags=("-mcpu=cortex-m4", "-mthumb", "-mfloat-abi=soft",
                 "-nostdlib", "-Wl,--gc-sections", "-lgcc"),
        output_name="mrx_ci_arm.elf",
        run_tests=False,
        size_tool="arm-none-eabi-size",
    ),
    "riscv32": TargetSpec(
        name="riscv32",
        default_cc="riscv64-unknown-elf-gcc",
        default_config="ci/baremetal/configs/test.config",
        platform_toml=None,
        baremetal=True,
        cflags=("-march=rv32imac", "-mabi=ilp32", "-Os", "-g",
                "-ffreestanding", "-ffunction-sections", "-fdata-sections",
                "-Wall", "-Wextra", "-Wno-sign-compare",
                "-Wno-unused-parameter"),
        ldflags=("-march=rv32imac", "-mabi=ilp32",
                 "-nostdlib", "-Wl,--gc-sections", "-lgcc"),
        output_name="mrx_ci_rv32.elf",
        run_tests=False,
        size_tool="riscv64-unknown-elf-size",
    ),
}


def run_cmd(cmd: list[str], env: dict[str, str] | None = None,
            cwd: Path = ROOT, capture: bool = False,
            timeout: int = 300) -> subprocess.CompletedProcess[str]:
    """Run a subprocess and exit cleanly on failure or timeout."""
    print(f"[ci] $ {' '.join(cmd)}", flush=True)
    try:
        res = subprocess.run(
            cmd,
            cwd=str(cwd),
            env=env,
            text=True,
            capture_output=capture,
            timeout=timeout,
        )
    except subprocess.TimeoutExpired as exc:
        raise SystemExit(
            f"[ci] ERROR: command timed out after {timeout}s: {cmd[0]}") from exc
    if res.returncode != 0:
        if capture:
            if res.stdout:
                print(res.stdout, end="")
            if res.stderr:
                print(res.stderr, end="", file=sys.stderr)
        from ci.toolchain import exit_description
        print(f"[ci] ERROR: {cmd[0]} exited with "
              f"{exit_description(res.returncode)}", file=sys.stderr)
        raise SystemExit(res.returncode)
    return res


def compiler_matches(machine: str, target: TargetSpec) -> bool:
    """Verify compiler target using the common toolchain policy."""
    from ci.toolchain import compiler_matches as matches

    return matches(machine, target.name)


def prepare_toolchain_env(cc_arg: str, target: TargetSpec,
                          allow_fallback: bool = False,
                          sanitize: bool = False,
                          pthread: bool = True) -> tuple[
    str, str | None, dict[str, str]]:
    """Locate and validate the compiler and its isolated environment."""
    from ci.toolchain import ToolchainError, discover

    try:
        toolchain = discover(
            "sanitize" if sanitize else target.name,
            None if allow_fallback else cc_arg, pthread=pthread)
    except ToolchainError as exc:
        raise SystemExit(f"[ci] ERROR: {exc}") from exc
    print(f"[ci] Compiler: {toolchain.compiler} ({toolchain.machine})",
          flush=True)
    return toolchain.compiler, toolchain.linker, toolchain.env


def platform_is_installed(target: TargetSpec) -> bool:
    """Reject foreign, incomplete, or locally modified platform installations."""
    roots = ("platform", "include/mrX/platform")
    installed = {
        p.relative_to(ROOT).as_posix(): p
        for directory in roots for p in (ROOT / directory).rglob("*")
        if p.is_file() and p.name != ".gitkeep"
    }
    state_dir = ROOT / ".platform"
    if not installed and not state_dir.exists():
        return False
    if target.baremetal:
        raise SystemExit(
            "[ci] ERROR: bare-metal CI requires an uninstalled platform; "
            "use a clean checkout or uninstall it explicitly")
    if state_dir.exists():
        try:
            manifest = json.loads(
                (state_dir / "manifest.json").read_text(encoding="utf-8"))
        except (OSError, ValueError) as exc:
            raise SystemExit(
                f"[ci] ERROR: invalid platform installation: {exc}") from exc
        if manifest.get("name") != "win":
            raise SystemExit("[ci] ERROR: installed platform is not Windows")
    source = ROOT / "arch" / "win"
    expected = {}
    for src_dir, dst_dir in (("platform", "platform"),
                             ("include/platform", "include/mrX/platform")):
        for path in (source / src_dir).rglob("*"):
            if path.is_file() and path.name != ".gitkeep":
                expected[
                    f"{dst_dir}/{path.relative_to(source / src_dir).as_posix()}"] = path
    if installed.keys() != expected.keys() or any(
            installed[name].read_bytes() != path.read_bytes()
            for name, path in expected.items()):
        raise SystemExit(
            "[ci] ERROR: existing platform differs from the Windows CI platform; "
            "use a clean checkout or uninstall it explicitly")
    return True


def validate_config(preset: Path, normalized: Path, kconfig: Path,
                    target: TargetSpec) -> None:
    """Reject unknown or silently normalized-away requested settings."""
    import kconfiglib

    config = kconfiglib.Kconfig(str(kconfig), warn=False)
    config.load_config(str(normalized))
    errors = []
    for number, line in enumerate(
            preset.read_text(encoding="utf-8").splitlines(), 1):
        match = re.fullmatch(r"CONFIG_(\w+)=(.*)", line)
        disabled = re.fullmatch(r"# CONFIG_(\w+) is not set", line)
        if not match and not disabled:
            continue
        name = (match or disabled).group(1)
        requested = match.group(2) if match else "n"
        if requested.startswith('"') and requested.endswith('"'):
            requested = kconfiglib.unescape(requested[1:-1])
        symbol = config.syms.get(name)
        actual = symbol.str_value if symbol is not None and symbol.nodes else None
        if actual != requested:
            errors.append(
                f"{preset.name}:{number}: {name}: requested {requested!r}, got {actual!r}")

    required = {
        "MR_USE_ARCH_64B" if target.name == "win64" else "MR_USE_ARCH_32B": "y"}
    if target.run_tests:
        required.update(MR_USE_PLATFORM="y", MR_USE_WIN="y", MR_USE_TEST="y")
    else:
        required["MR_USE_PLATFORM"] = "n"
    for name, requested in required.items():
        symbol = config.syms.get(name)
        if symbol is None or symbol.str_value != requested:
            errors.append(f"{target.name}: requires {name}={requested}")
    if errors:
        raise SystemExit(
            "[ci] ERROR: configuration mismatch:\n  " + "\n  ".join(errors))
    print(f"[ci] Configuration verified: {preset.name}", flush=True)


def response_file_arg(path: Path) -> str:
    """Quote a path for GNU response-file parsing (including spaces)."""
    return '"' + path.as_posix().replace("\\", "\\\\").replace('"', '\\"') + '"'


def export_default_ld_script(ld_path: str, out_lds: Path,
                             env: dict[str, str]) -> None:
    """Extract the default GNU ld linker script so sections can be patched."""
    res = run_cmd([ld_path, "--verbose"], env=env, capture=True)
    lines = res.stdout.splitlines()
    sep_indices = [i for i, line in enumerate(lines) if
                   line.startswith("==========")]
    if len(sep_indices) < 2:
        raise SystemExit(
            "[ci] ERROR: failed to parse default linker script from 'ld --verbose'")
    script_body = "\n".join(lines[sep_indices[0] + 1: sep_indices[1]]) + "\n"
    out_lds.parent.mkdir(parents=True, exist_ok=True)
    out_lds.write_text(script_body, encoding="utf-8")


def collect_sources(target: TargetSpec) -> list[Path]:
    """Collect all C translation units for the target build."""
    folders = ["kernel", "libc", "drivers", "fs", "test"]
    if not target.baremetal:
        folders.append("platform")

    srcs: list[Path] = []
    for folder in folders:
        base = ROOT / folder
        if base.is_dir():
            srcs.extend(sorted(base.rglob("*.c")))
    if target.baremetal:
        srcs.append(ROOT / "ci" / "baremetal" / "stub.c")
    else:
        srcs.append(ROOT / "ci" / "win" / "sim_test.c")
        srcs.append(ROOT / "ci" / "win" / "main.c")

    seen: set[Path] = set()
    unique: list[Path] = []
    for path in srcs:
        resolved = path.resolve()
        if resolved not in seen:
            seen.add(resolved)
            unique.append(path)
    return unique


def compile_one(cc: str, src: Path, obj_dir: Path, inc_dirs: list[Path],
                cflags: list[str], env: dict[str, str]) -> tuple[
    Path, Path, int, str]:
    """Compile a single C translation unit into an object file."""
    rel = src.resolve().relative_to(ROOT.resolve()).as_posix()
    digest = hashlib.sha1(rel.encode("utf-8")).hexdigest()[:10]
    obj = obj_dir / f"{src.stem}_{digest}.o"
    cmd = [cc, "-c", *cflags]
    for inc in inc_dirs:
        cmd.extend(["-I", str(inc)])
    cmd.extend([str(src), "-o", str(obj)])
    try:
        res = subprocess.run(cmd, cwd=str(ROOT), env=env, text=True,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             timeout=180)
    except subprocess.TimeoutExpired:
        return src, obj, 1, f"[ci] ERROR: compilation timed out: {src}\n"
    return src, obj, res.returncode, res.stdout


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    """Parse and validate CLI arguments for the CI runner."""
    parser = argparse.ArgumentParser(
        description="mrX CI single-target test runner",
        epilog="No arguments run the full suite; use --all --help for suite options.")
    parser.add_argument("--target", choices=sorted(TARGETS), default="win64",
                        help="Target profile (default: win64)")
    parser.add_argument("--cc", default=None,
                        help="C compiler executable (default: determined by --target)")
    parser.add_argument("--config", default=None,
                        help="Kconfig .config preset (default: determined by --target)")
    parser.add_argument("--build-dir", default=None,
                        help="Build output directory (default: unique job under build/ci/<target>)")
    parser.add_argument("--jobs", "-j", type=int, default=os.cpu_count() or 4,
                        help="Parallel compile jobs")
    scripts_group = parser.add_mutually_exclusive_group()
    scripts_group.add_argument("--skip-scripts", action="store_true",
                               help="Skip Python scripts/tests")
    scripts_group.add_argument("--only-scripts", action="store_true",
                               help="Only run Python scripts/tests")
    parser.add_argument("--python-coverage", action="store_true",
                        help="Run script tests with the CI coverage threshold")
    parser.add_argument("--keep-workspace", "--keep-platform",
                        dest="keep_platform", action="store_true",
                        help="Keep the private source workspace and platform")
    parser.add_argument("--pthread", action="store_true", default=True,
                        help="Enable MR_USE_TEST_PTHREAD concurrency tests (host only, default: on)")
    parser.add_argument("--no-pthread", dest="pthread", action="store_false",
                        help="Disable MR_USE_TEST_PTHREAD concurrency tests")
    parser.add_argument("--coverage", action="store_true",
                        help="Enable gcov/gcovr C code coverage (host targets only)")
    parser.add_argument("--coverage-min-lines", type=int, metavar="PERCENT",
                        help="Fail if C line coverage falls below this percentage")
    parser.add_argument("--sanitize", action="store_true",
                        help="Enable ASan and UBSan with MSYS2 CLANG64 (Win64 host-libc)")
    parser.add_argument("--optimize", action="store_true",
                        help="Build Windows C tests with -O2 instead of -O0")
    parser.add_argument("--werror", action="store_true",
                        help="Treat C compiler warnings as errors")
    test_group = parser.add_mutually_exclusive_group()
    test_group.add_argument("--suite", help="Run a single MR_TEST suite")
    test_group.add_argument("--case", nargs=2, metavar=("SUITE", "NAME"),
                            help="Run a single MR_TEST case")
    parser.add_argument("--test-timeout", type=int, default=600,
                        help="Maximum seconds for C tests (default: 600)")

    args = parser.parse_args(argv)
    if args.coverage_min_lines is not None:
        if not args.coverage or not 0 <= args.coverage_min_lines <= 100:
            parser.error(
                "--coverage-min-lines requires --coverage and a percentage from 0 to 100")
    if args.jobs <= 0 or args.test_timeout <= 0:
        parser.error("--jobs and --test-timeout must be positive")
    if args.python_coverage and not args.only_scripts:
        parser.error("--python-coverage requires --only-scripts")
    target = TARGETS[args.target]
    if args.sanitize and (
            target.name != "win64" or args.only_scripts or args.coverage):
        parser.error(
            "--sanitize requires a Windows 64-bit C test build without --coverage")
    if args.sanitize and args.optimize:
        parser.error(
            "--sanitize uses -O1 and cannot be combined with --optimize")
    if args.optimize and (target.baremetal or args.only_scripts):
        parser.error("--optimize requires a Windows C test build")
    if args.werror and args.only_scripts:
        parser.error("--werror requires a C build")
    if target.baremetal and (args.suite or args.case):
        parser.error("--suite and --case require a runnable host target")
    return args


def prepare_generated_files(target: TargetSpec, preset_rel: str,
                            build_dir: Path,
                            gen_inc: Path, ld_path: str | None,
                            env: dict[str, str]) -> Path | None:
    """Generate Kconfig and HTC headers and patch the GNU ld linker script."""
    cfg_copy = build_dir / ".config"
    preset = (ROOT / preset_rel).resolve()
    kconfig = ROOT / ("ci/baremetal/Kconfig" if target.baremetal else "Kconfig")
    if preset == cfg_copy:
        raise SystemExit("[ci] ERROR: preset must not be the generated .config")

    shutil.copyfile(preset, cfg_copy)

    run_cmd([
        sys.executable, "scripts", "kconfig", "--no-ui",
        "-k", str(kconfig), "-c", str(cfg_copy),
        "-o", str(gen_inc / "mrX" / "mr_config.h"),
    ], env=env)
    validate_config(preset, cfg_copy, kconfig, target)

    run_cmd([
        sys.executable, "scripts", "htc",
        "-i", "test/drivers/fixtures/driver.hts",
        "-o", str(gen_inc / "mrX" / "mr_hardgen.h"),
        "--no-cpp",
    ], env=env)

    lds_path = build_dir / f"{target.name}.lds"
    if target.baremetal:
        shutil.copyfile(ROOT / "ci" / "baremetal" / "baremetal.lds", lds_path)
    elif ld_path:
        export_default_ld_script(ld_path, lds_path, env)
    else:
        # LLD/COFF sorts registry subsections directly.
        return None

    run_cmd([
        sys.executable, "scripts", "sections",
        "-i", str(lds_path),
    ], env=env)
    return lds_path


def compile_sources(cc_path: str, srcs: list[Path], obj_dir: Path,
                    inc_dirs: list[Path], cflags: list[str], jobs: int,
                    env: dict[str, str]) -> list[Path] | None:
    """Compile all translation units in parallel; return None on any error."""
    objs: list[Path] = []
    failed = False
    print(f"[ci] Compiling {len(srcs)} translation units with {jobs} jobs...",
          flush=True)
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futs = [
            pool.submit(compile_one, cc_path, src, obj_dir, inc_dirs, cflags,
                        env)
            for src in srcs
        ]
        step = max(1, len(srcs) // 10)
        for completed, fut in enumerate(as_completed(futs), 1):
            src, obj, rc, out = fut.result()
            if env.get("MRX_CI_PROGRESS") and (
                    completed % step == 0 or completed == len(srcs)):
                print(f"[ci] Progress: Compiling {completed}/{len(srcs)}",
                      flush=True)
            if out:
                print(out, end="")
            if rc != 0:
                print(f"[ci] FAILED compiling {src}", file=sys.stderr)
                failed = True
            else:
                objs.append(obj)
    return None if failed else objs


def link_binary(cc_path: str, objs: list[Path], lds_path: Path | None,
                out_path: Path,
                target: TargetSpec, use_pthread: bool, coverage: bool,
                build_dir: Path, env: dict[str, str],
                sanitize: bool = False) -> None:
    """Link object files using a response file to stay under CLI length limits."""
    rsp_path = build_dir / "link.rsp"
    rsp_lines = [response_file_arg(obj) for obj in sorted(objs)]
    rsp_path.write_text("\n".join(rsp_lines) + "\n", encoding="utf-8")

    link_cmd = [cc_path, f"@{rsp_path}"]
    if lds_path:
        link_cmd.extend(("-Xlinker", "-T", "-Xlinker", str(lds_path)))
    if sanitize:
        link_cmd.extend(("-fuse-ld=lld", SANITIZERS))
    link_cmd.extend(target.ldflags)
    if use_pthread:
        link_cmd.append("-lpthread")
    if coverage:
        link_cmd.append("--coverage")
    link_cmd.extend(["-o", str(out_path)])
    run_cmd(link_cmd, env=env)


def generate_coverage_report(build_dir: Path, obj_dir: Path,
                             env: dict[str, str],
                             min_lines: int | None) -> None:
    """Generate HTML and Cobertura XML coverage reports with gcovr."""
    cov_dir = build_dir / "coverage"
    cov_dir.mkdir(parents=True, exist_ok=True)
    gcov_bin = shutil.which("gcov", path=env["PATH"])
    # Use the same interpreter and private Python dependency cache as CI.
    gcovr_cmd = [sys.executable, "-m", "gcovr"]
    gcovr_cmd.extend([
        "-r", str(ROOT),
        str(obj_dir),
        "--filter", "kernel/",
        "--filter", "libc/",
        "--filter", "drivers/",
        "--filter", "fs/",
        "--exclude-throw-branches",
        "--print-summary",
        "--html-details", str(cov_dir / "index.html"),
        "--cobertura", str(build_dir / "coverage.xml"),
    ])
    if gcov_bin:
        # gcovr parses this option as a command using POSIX shell quoting.
        gcovr_cmd.extend(["--gcov-executable", shlex.quote(Path(gcov_bin).as_posix())])
    if min_lines is not None:
        gcovr_cmd.extend(["--fail-under-line", str(min_lines)])
    run_cmd(gcovr_cmd, env=env)


def _clear_coverage_report(build_dir: Path) -> None:
    """Remove stale coverage reports before starting a new job."""
    (build_dir / "coverage.xml").unlink(missing_ok=True)
    coverage_dir = build_dir / "coverage"
    if coverage_dir.exists():
        shutil.rmtree(coverage_dir)


def run_target(args: argparse.Namespace) -> int:
    """Execute build, link, and test/size-check phases for one target."""
    target = TARGETS[args.target]
    if args.coverage and target.baremetal:
        raise SystemExit(
            f"[ci] ERROR: --coverage is not supported for bare-metal target '{target.name}'")

    cc_arg = args.cc or ("clang" if args.sanitize else target.default_cc)
    config_rel = args.config or (
        "ci/win/configs/host_libc.config" if args.sanitize else target.default_config)
    build_name = "win64-sanitizers" if args.sanitize else target.name
    build_rel = args.build_dir or f"build/ci/{build_name}"
    build_dir = (ROOT / build_rel).resolve()
    if args.coverage:
        _clear_coverage_report(build_dir)

    cc_path, ld_path, env = prepare_toolchain_env(
        cc_arg, target, allow_fallback=args.cc is None,
        sanitize=args.sanitize, pthread=args.pthread)
    if args.sanitize:
        # Let the RAMFS allocation-boundary test observe a failed allocation.
        env.setdefault("ASAN_OPTIONS", "allocator_may_return_null=1")
        env.setdefault("UBSAN_OPTIONS", "print_stacktrace=1")
    gen_inc = build_dir / "include"
    obj_dir = build_dir / "obj"
    obj_dir.mkdir(parents=True, exist_ok=True)
    # Keep compiler temporary files inside build_dir for sandbox compatibility
    tmp_dir = build_dir / "tmp"
    tmp_dir.mkdir(parents=True, exist_ok=True)
    env["TMP"] = str(tmp_dir)
    env["TEMP"] = str(tmp_dir)

    platform_was_installed = platform_is_installed(target)
    installed_platform = False
    succeeded = False

    try:
        print(
            f"\n=== [2/4] Prepare target '{target.name}' headers & linker script ===",
            flush=True)
        if target.platform_toml and not platform_was_installed:
            run_cmd([sys.executable, "scripts", "platform", "install",
                     "-i", target.platform_toml], env=env)
            installed_platform = True

        lds_path = prepare_generated_files(target, config_rel, build_dir,
                                           gen_inc, ld_path, env)

        print(f"\n=== [3/4] Compile & link '{target.name}' ===", flush=True)
        inc_dirs = [gen_inc, ROOT / "include"]
        srcs = collect_sources(target)
        cflags = list(target.cflags)
        if not target.baremetal:
            if args.sanitize:
                cflags.extend(("-O1", SANITIZERS, "-fno-sanitize-recover=all",
                               "-fno-omit-frame-pointer",
                               "-D__COFF_DOLLAR_SECTIONS__"))
            else:
                cflags.append("-O2" if args.optimize else "-O0")
        if args.werror:
            cflags.append("-Werror")
        picolibc_inc = Path("/usr/lib/picolibc/riscv64-unknown-elf/include")
        if target.name == "riscv32" and picolibc_inc.is_dir():
            cflags.extend(["-isystem", str(picolibc_inc)])
        use_pthread = args.pthread and not target.baremetal
        if use_pthread:
            cflags.append("-DMR_USE_TEST_PTHREAD")
        if args.coverage:
            for pattern in ("*.gcda", "*.gcno"):
                for path in obj_dir.glob(pattern):
                    path.unlink()
            cflags.extend(["--coverage", "-fprofile-update=atomic"])

        objs = compile_sources(cc_path, srcs, obj_dir, inc_dirs, cflags,
                               args.jobs, env)
        if objs is None:
            return 1

        out_path = build_dir / target.output_name
        link_binary(cc_path, objs, lds_path, out_path, target,
                    use_pthread, args.coverage, build_dir, env,
                    sanitize=args.sanitize)

        if target.run_tests:
            print("\n=== [4/4] Run full mrX C test suite ===", flush=True)
            test_cmd = [str(out_path)]
            if args.case:
                test_cmd.extend(args.case)
            elif args.suite:
                test_cmd.append(args.suite)
            run_cmd(test_cmd, env=env, cwd=build_dir, timeout=args.test_timeout)
            if args.coverage:
                generate_coverage_report(build_dir, obj_dir, env,
                                         args.coverage_min_lines)
        else:
            print(
                f"\n=== [4/4] Cross-compile output summary ({target.name}) ===",
                flush=True)
            if target.size_tool:
                size_bin = shutil.which(target.size_tool, path=env["PATH"])
                if size_bin:
                    run_cmd([size_bin, str(out_path)], env=env)
        succeeded = True
        return 0
    finally:
        if installed_platform and (
        not args.keep_platform) and target.platform_toml:
            try:
                run_cmd([sys.executable, "scripts", "platform", "uninstall",
                         "-i", target.platform_toml], env=env)
            except (SystemExit, OSError) as exc:
                if succeeded:
                    raise
                print(f"[ci] ERROR: platform cleanup also failed: {exc}",
                      file=sys.stderr)


def _run_job(argv: list[str]) -> int:
    """Execute one job inside its private source workspace."""
    args = parse_args(argv)
    if not args.skip_scripts:
        print("\n=== [1/4] Host CLI unit tests ===", flush=True)
        tests = ["-m", "unittest", "discover", "-s", "scripts/tests", "-v"]
        if args.python_coverage:
            build = Path(args.build_dir)
            env = os.environ.copy()
            env["COVERAGE_RCFILE"] = str(ROOT / "ci/coveragerc")
            env["COVERAGE_FILE"] = str(build / ".coverage")
            run_cmd([sys.executable, "-m", "coverage", "run", *tests], env=env)
            run_cmd([sys.executable, "-m", "coverage", "xml",
                     "--fail-under=0", "-o", str(build / "coverage.xml")],
                    env=env)
            run_cmd([sys.executable, "-m", "coverage", "report", "-m"], env=env)
        else:
            run_cmd([sys.executable, *tests])
        if args.only_scripts:
            return 0
    return run_target(args)


def main(argv: list[str] | None = None) -> int:
    """Allocate isolated source and output directories for the job."""
    from ci.workspace import (
        exclusive_output, invoke_job, isolated_workspace,
        resolve_output_dir, validate_output_contents,
    )

    from ci.toolchain import suppress_windows_dialogs
    from ci.scheduler import is_suite_command, main as run_suite

    suppress_windows_dialogs()
    argv = list(sys.argv[1:] if argv is None else argv)
    if is_suite_command(argv):
        return run_suite(ROOT, argv)
    args = parse_args(argv)
    from ci.install import cached_env
    from ci.toolchain import ToolchainError, requested_compiler

    env = cached_env(ROOT, dict(os.environ))
    if not args.only_scripts:
        try:
            cc = requested_compiler(
                "sanitize" if args.sanitize else args.target, args.cc, env)
        except ToolchainError as exc:
            raise SystemExit(f"[ci] ERROR: {exc}") from None
        if cc:
            argv.extend(("--cc", cc))
    if args.build_dir is None:
        name = ("scripts" if args.only_scripts else
                "win64-sanitizers" if args.sanitize else args.target)
        base = resolve_output_dir(ROOT, ROOT / "build" / "ci" / name)
        base.mkdir(parents=True, exist_ok=True)
        build_dir = Path(tempfile.mkdtemp(prefix="job-", dir=base))
    else:
        build_dir = resolve_output_dir(ROOT, ROOT / args.build_dir)
    validate_output_contents(ROOT, build_dir)

    config = (ROOT / args.config).resolve() if args.config else None
    if config == build_dir / ".config":
        raise SystemExit("[ci] ERROR: preset must not be the generated .config")

    with exclusive_output(build_dir):
        if args.coverage or args.python_coverage:
            _clear_coverage_report(build_dir)
        print(f"[ci] Build output: {build_dir}", flush=True)
        with isolated_workspace(
                ROOT, parent=build_dir, keep=args.keep_platform,
                excluded=(build_dir,),
        ) as workspace:
            job_args = [*argv, "--build-dir", str(build_dir)]
            if config is not None:
                preset = workspace / ".ci-input" / config.name
                preset.parent.mkdir()
                shutil.copyfile(config, preset)
                job_args.extend(("--config", str(preset)))
            return invoke_job(workspace, "ci.run", job_args, env=env)


if __name__ == "__main__":
    sys.path.insert(0, str(ROOT))
    raise SystemExit(main())
