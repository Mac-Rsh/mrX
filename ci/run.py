#!/usr/bin/env python3
"""mrX local & CI multi-target test and cross-compilation runner."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
from contextlib import contextmanager
from dataclasses import dataclass
import errno
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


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
                "-Wall", "-Wextra", "-Wno-sign-compare", "-Wno-unused-parameter"),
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
                "-Wall", "-Wextra", "-Wno-sign-compare", "-Wno-unused-parameter"),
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
        raise SystemExit(f"[ci] ERROR: command timed out after {timeout}s: {cmd[0]}") from exc
    if res.returncode != 0:
        if capture:
            if res.stdout:
                print(res.stdout, end="")
            if res.stderr:
                print(res.stderr, end="", file=sys.stderr)
        raise SystemExit(res.returncode)
    return res


def compiler_matches(machine: str, target: TargetSpec) -> bool:
    """Verify compiler `-dumpmachine` output matches the requested target."""
    machine = machine.lower()
    if target.name == "win64":
        return machine.startswith("x86_64-") and (
            "mingw" in machine or machine.endswith("-windows-gnu"))
    if target.name == "win32":
        return re.match(r"i[3-6]86-", machine) is not None and "mingw" in machine
    if target.name == "arm-none-eabi":
        return machine.startswith("arm-") and "eabi" in machine
    return machine.startswith(("riscv32-", "riscv64-")) and "elf" in machine


def prepare_toolchain_env(cc_arg: str, target: TargetSpec,
                          allow_fallback: bool = False,
                          sanitize: bool = False) -> tuple[str, str | None, dict[str, str]]:
    """Locate a matching compiler, companion linker, and adjusted PATH."""
    candidates = [shutil.which(cc_arg)]
    if allow_fallback and not target.baremetal:
        candidates.extend(
            (r"C:\msys64\mingw32\bin\gcc.exe",)
            if target.name == "win32"
            else (r"C:\msys64\ucrt64\bin\gcc.exe",
                  r"C:\msys64\mingw64\bin\gcc.exe")
        )

    rejected = []
    for candidate in dict.fromkeys(candidates):
        if not candidate or not Path(candidate).is_file():
            continue
        cc_path = str(Path(candidate).resolve())
        cc_dir = str(Path(cc_path).parent)
        env = os.environ.copy()
        env["PATH"] = cc_dir + os.pathsep + env.get("PATH", "")
        try:
            probe = subprocess.run([cc_path, "-dumpmachine"], env=env,
                                   capture_output=True, text=True, timeout=15)
        except (OSError, subprocess.TimeoutExpired) as exc:
            rejected.append(f"{cc_path}: {exc}")
            continue
        machine = probe.stdout.strip()
        if probe.returncode != 0 or not compiler_matches(machine, target):
            rejected.append(f"{cc_path}: {machine or 'unknown target'}")
            continue

        ld_path = None
        if sanitize:
            if not shutil.which("ld.lld", path=cc_dir):
                rejected.append(f"{cc_path}: missing companion LLD")
                continue
        elif not target.baremetal:
            ld_path = shutil.which("ld", path=cc_dir)
            if not ld_path:
                rejected.append(f"{cc_path}: missing companion GNU ld")
                continue
        print(f"[ci] Compiler target: {machine}", flush=True)
        return cc_path, ld_path, env

    details = "; ".join(rejected) or "not found"
    raise SystemExit(f"[ci] ERROR: compiler '{cc_arg}' unsuitable for {target.name}: {details}")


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
        raise SystemExit("[ci] ERROR: bare-metal CI requires an uninstalled platform; "
                         "use a clean checkout or uninstall it explicitly")
    if state_dir.exists():
        try:
            manifest = json.loads((state_dir / "manifest.json").read_text(encoding="utf-8"))
        except (OSError, ValueError) as exc:
            raise SystemExit(f"[ci] ERROR: invalid platform installation: {exc}") from exc
        if manifest.get("name") != "win":
            raise SystemExit("[ci] ERROR: installed platform is not Windows")
    source = ROOT / "arch" / "win"
    expected = {}
    for src_dir, dst_dir in (("platform", "platform"),
                             ("include/platform", "include/mrX/platform")):
        for path in (source / src_dir).rglob("*"):
            if path.is_file() and path.name != ".gitkeep":
                expected[f"{dst_dir}/{path.relative_to(source / src_dir).as_posix()}"] = path
    if installed.keys() != expected.keys() or any(
            installed[name].read_bytes() != path.read_bytes()
            for name, path in expected.items()):
        raise SystemExit("[ci] ERROR: existing platform differs from the Windows CI platform; "
                         "use a clean checkout or uninstall it explicitly")
    return True


def validate_config(preset: Path, normalized: Path, kconfig: Path,
                    target: TargetSpec) -> None:
    """Reject unknown or silently normalized-away requested settings."""
    import kconfiglib

    config = kconfiglib.Kconfig(str(kconfig), warn=False)
    config.load_config(str(normalized))
    errors = []
    for number, line in enumerate(preset.read_text(encoding="utf-8").splitlines(), 1):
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
            errors.append(f"{preset.name}:{number}: {name}: requested {requested!r}, got {actual!r}")

    required = {"MR_USE_ARCH_64B" if target.name == "win64" else "MR_USE_ARCH_32B": "y"}
    if target.run_tests:
        required.update(MR_USE_PLATFORM="y", MR_USE_WIN="y", MR_USE_TEST="y")
    else:
        required["MR_USE_PLATFORM"] = "n"
    for name, requested in required.items():
        symbol = config.syms.get(name)
        if symbol is None or symbol.str_value != requested:
            errors.append(f"{target.name}: requires {name}={requested}")
    if errors:
        raise SystemExit("[ci] ERROR: configuration mismatch:\n  " + "\n  ".join(errors))
    print(f"[ci] Configuration verified: {preset.name}", flush=True)


def response_file_arg(path: Path) -> str:
    """Quote a path for GNU response-file parsing (including spaces)."""
    return '"' + path.as_posix().replace("\\", "\\\\").replace('"', '\\"') + '"'


def export_default_ld_script(ld_path: str, out_lds: Path,
                             env: dict[str, str]) -> None:
    """Extract the default GNU ld linker script so sections can be patched."""
    res = run_cmd([ld_path, "--verbose"], env=env, capture=True)
    lines = res.stdout.splitlines()
    sep_indices = [i for i, line in enumerate(lines) if line.startswith("==========")]
    if len(sep_indices) < 2:
        raise SystemExit("[ci] ERROR: failed to parse default linker script from 'ld --verbose'")
    script_body = "\n".join(lines[sep_indices[0] + 1 : sep_indices[1]]) + "\n"
    out_lds.parent.mkdir(parents=True, exist_ok=True)
    out_lds.write_text(script_body, encoding="utf-8")


def collect_sources(generated_c: list[Path], target: TargetSpec) -> list[Path]:
    """Collect all C translation units for the target build."""
    folders = ["kernel", "libc", "drivers", "fs", "modules", "test"]
    if not target.baremetal:
        folders.append("platform")

    srcs: list[Path] = []
    for folder in folders:
        base = ROOT / folder
        if base.is_dir():
            srcs.extend(sorted(base.rglob("*.c")))
    srcs.extend(generated_c)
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
                cflags: list[str], env: dict[str, str]) -> tuple[Path, Path, int, str]:
    """Compile a single C translation unit into an object file."""
    rel = str(src.resolve())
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
    parser = argparse.ArgumentParser(description="mrX CI multi-target test runner")
    parser.add_argument("--target", choices=sorted(TARGETS), default="win64",
                        help="Target profile (default: win64)")
    parser.add_argument("--cc", default=None,
                        help="C compiler executable (default: determined by --target)")
    parser.add_argument("--config", default=None,
                        help="Kconfig .config preset (default: determined by --target)")
    parser.add_argument("--build-dir", default=None,
                        help="Build output directory (default: build/ci/<target>)")
    parser.add_argument("--jobs", "-j", type=int, default=os.cpu_count() or 4,
                        help="Parallel compile jobs")
    scripts_group = parser.add_mutually_exclusive_group()
    scripts_group.add_argument("--skip-scripts", action="store_true",
                               help="Skip Python scripts/tests")
    scripts_group.add_argument("--only-scripts", action="store_true",
                               help="Only run Python scripts/tests")
    parser.add_argument("--keep-platform", action="store_true",
                        help="Keep installed platform/ files after run")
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
                        help="Treat Windows C compiler warnings as errors")
    test_group = parser.add_mutually_exclusive_group()
    test_group.add_argument("--suite", help="Run a single MR_TEST suite")
    test_group.add_argument("--case", nargs=2, metavar=("SUITE", "NAME"),
                            help="Run a single MR_TEST case")
    parser.add_argument("--test-timeout", type=int, default=600,
                        help="Maximum seconds for C tests (default: 600)")
    parser.add_argument("--riscv-tests", type=Path,
                        help="Build and register upstream RV32 tests from this pinned checkout")
    parser.add_argument("--riscv-tests-loop", choices=("off", "shared", "private"),
                        help="Override the XVM loop mode for an upstream RV32 test build")

    args = parser.parse_args(argv)
    if args.coverage_min_lines is not None:
        if not args.coverage or not 0 <= args.coverage_min_lines <= 100:
            parser.error("--coverage-min-lines requires --coverage and a percentage from 0 to 100")
    if args.jobs <= 0 or args.test_timeout <= 0:
        parser.error("--jobs and --test-timeout must be positive")
    target = TARGETS[args.target]
    if args.sanitize and (target.name != "win64" or args.only_scripts or args.coverage):
        parser.error("--sanitize requires a Windows 64-bit C test build without --coverage")
    if args.sanitize and args.optimize:
        parser.error("--sanitize uses -O1 and cannot be combined with --optimize")
    if (args.optimize or args.werror) and (target.baremetal or args.only_scripts):
        parser.error("--optimize and --werror require a Windows C test build")
    if target.baremetal and (args.suite or args.case):
        parser.error("--suite and --case require a runnable host target")
    if args.riscv_tests and (target.baremetal or args.only_scripts):
        parser.error("--riscv-tests requires a runnable C test build")
    if args.riscv_tests_loop and not args.riscv_tests:
        parser.error("--riscv-tests-loop requires --riscv-tests")
    return args


def build_effective_preset(preset: Path, build_dir: Path,
                           riscv_tests_loop: str | None) -> Path:
    """Apply optional XVM loop-mode overrides to a Kconfig preset."""
    if not riscv_tests_loop:
        return preset
    switches = {
        "MR_USE_MODULE_XVM_RISCV32_LOOP_ACCEL": riscv_tests_loop != "off",
        "MR_USE_MODULE_XVM_RISCV32_LOOP_SHARED": riscv_tests_loop == "shared",
    }
    lines = preset.read_text(encoding="utf-8").splitlines()
    for name, enabled in switches.items():
        lines = [line for line in lines if not re.fullmatch(
            rf"CONFIG_{name}=.*|# CONFIG_{name} is not set", line)]
        lines.append(f"CONFIG_{name}=y" if enabled else f"# CONFIG_{name} is not set")
    effective_preset = build_dir / "riscv-tests.config"
    if effective_preset == preset:
        raise SystemExit("[ci] ERROR: preset must not be the generated riscv-tests.config")
    effective_preset.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return effective_preset


def prepare_generated_files(target: TargetSpec, preset_rel: str, build_dir: Path,
                            gen_inc: Path, ld_path: str | None, env: dict[str, str],
                            riscv_tests_loop: str | None) -> tuple[Path | None, list[Path]]:
    """Generate Kconfig, HTC, xrpc-idl headers/sources, and patched linker script."""
    cfg_copy = build_dir / ".config"
    preset = (ROOT / preset_rel).resolve()
    kconfig = ROOT / ("ci/baremetal/Kconfig" if target.baremetal else "Kconfig")
    if preset == cfg_copy:
        raise SystemExit("[ci] ERROR: preset must not be the generated .config")

    preset = build_effective_preset(preset, build_dir, riscv_tests_loop)
    shutil.copyfile(preset, cfg_copy)

    run_cmd([
        sys.executable, "scripts/cli.py", "kconfig", "--no-ui",
        "-k", str(kconfig), "-c", str(cfg_copy),
        "-o", str(gen_inc / "mrX" / "mr_config.h"),
    ], env=env)
    validate_config(preset, cfg_copy, kconfig, target)

    run_cmd([
        sys.executable, "scripts/cli.py", "htc",
        "-i", "test/drivers/fixtures/driver.hts",
        "-o", str(gen_inc / "mrX" / "mr_hardgen.h"),
        "--no-cpp",
    ], env=env)

    xrpc_idl_c = build_dir / "xrpc_idl.c"
    run_cmd([
        sys.executable, "scripts/cli.py", "xrpc-idl",
        "-i", "test/modules/xrpc/xrpc.idl",
        "-o", str(gen_inc / "mrX" / "modules" / "xrpc" / "mr_xrpc_idl.h"),
        "-c", str(xrpc_idl_c),
        "--no-cpp",
    ], env=env)

    lds_path = build_dir / f"{target.name}.lds"
    if target.baremetal:
        shutil.copyfile(ROOT / "ci" / "baremetal" / "baremetal.lds", lds_path)
    elif ld_path:
        export_default_ld_script(ld_path, lds_path, env)
    else:
        # LLD/COFF sorts registry subsections directly.
        return None, [xrpc_idl_c]

    run_cmd([
        sys.executable, "scripts/cli.py", "sections",
        "-i", str(lds_path),
    ], env=env)
    return lds_path, [xrpc_idl_c]


def compile_sources(cc_path: str, srcs: list[Path], obj_dir: Path,
                    inc_dirs: list[Path], cflags: list[str], jobs: int,
                    env: dict[str, str]) -> list[Path] | None:
    """Compile all translation units in parallel; return None on any error."""
    objs: list[Path] = []
    failed = False
    print(f"[ci] Compiling {len(srcs)} translation units with {jobs} jobs...", flush=True)
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futs = [
            pool.submit(compile_one, cc_path, src, obj_dir, inc_dirs, cflags, env)
            for src in srcs
        ]
        for fut in as_completed(futs):
            src, obj, rc, out = fut.result()
            if out:
                print(out, end="")
            if rc != 0:
                print(f"[ci] FAILED compiling {src}", file=sys.stderr)
                failed = True
            else:
                objs.append(obj)
    return None if failed else objs


def link_binary(cc_path: str, objs: list[Path], lds_path: Path | None, out_path: Path,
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


def generate_coverage_report(build_dir: Path, obj_dir: Path, env: dict[str, str],
                             min_lines: int | None) -> None:
    """Generate HTML and Cobertura XML coverage reports with gcovr."""
    cov_dir = build_dir / "coverage"
    cov_dir.mkdir(parents=True, exist_ok=True)
    gcov_bin = shutil.which("gcov", path=env["PATH"])
    gcovr_bin = shutil.which("gcovr")
    gcovr_cmd = [gcovr_bin] if gcovr_bin else [sys.executable, "-m", "gcovr"]
    gcovr_cmd.extend([
        "-r", str(ROOT),
        str(obj_dir),
        "--filter", "kernel/",
        "--filter", "libc/",
        "--filter", "drivers/",
        "--filter", "fs/",
        "--filter", "modules/",
        "--exclude-throw-branches",
        "--print-summary",
        "--html-details", str(cov_dir / "index.html"),
        "--cobertura", str(build_dir / "coverage.xml"),
    ])
    if gcov_bin:
        gcovr_cmd.extend(["--gcov-executable", gcov_bin.replace("\\", "/")])
    if min_lines is not None:
        gcovr_cmd.extend(["--fail-under-line", str(min_lines)])
    run_cmd(gcovr_cmd, env=env)


@contextmanager
def workspace_lock():
    """Keep the shared platform files stable for this entire target run."""
    path = ROOT / ".mrx-ci.lock"
    # Keep the lock file in place so contenders always lock the same file.
    with path.open("a+b") as lock:
        try:
            if os.name == "nt":
                import msvcrt

                lock.seek(0)
                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl

                fcntl.flock(lock.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            if exc.errno not in (errno.EACCES, errno.EAGAIN):
                raise
            raise SystemExit(f"[ci] ERROR: another CI target is running in {ROOT}") from exc
        yield


def run_target(args: argparse.Namespace) -> int:
    with workspace_lock():
        return build_target(args)


def build_target(args: argparse.Namespace) -> int:
    """Execute build, link, and test/size-check phases for one target."""
    target = TARGETS[args.target]
    if args.coverage and target.baremetal:
        raise SystemExit(f"[ci] ERROR: --coverage is not supported for bare-metal target '{target.name}'")

    cc_arg = args.cc or ("clang" if args.sanitize else target.default_cc)
    config_rel = args.config or (
        "ci/win/configs/host_libc.config" if args.sanitize else target.default_config)
    build_name = "win64-sanitizers" if args.sanitize else target.name
    build_rel = args.build_dir or f"build/ci/{build_name}"
    build_dir = (ROOT / build_rel).resolve()
    if args.coverage:
        # Remove the previous report before any build step can fail.
        (build_dir / "coverage.xml").unlink(missing_ok=True)
        coverage_dir = build_dir / "coverage"
        if coverage_dir.exists():
            shutil.rmtree(coverage_dir)

    cc_path, ld_path, env = prepare_toolchain_env(
        cc_arg, target, allow_fallback=args.cc is None and not args.sanitize,
        sanitize=args.sanitize)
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
        print(f"\n=== [2/4] Prepare target '{target.name}' headers & linker script ===", flush=True)
        if target.platform_toml and not platform_was_installed:
            run_cmd([sys.executable, "scripts/cli.py", "platform", "install",
                     "-i", target.platform_toml], env=env)
            installed_platform = True

        lds_path, generated_c = prepare_generated_files(
            target, config_rel, build_dir, gen_inc, ld_path, env, args.riscv_tests_loop)

        print(f"\n=== [3/4] Compile & link '{target.name}' ===", flush=True)
        inc_dirs = [gen_inc, ROOT / "include"]
        if args.riscv_tests:
            adapter = ROOT / "ci" / "xvm_isa"
            guest_dir = build_dir / "riscv-tests"
            guest_dir.mkdir(exist_ok=True)
            guest_c = guest_dir / "riscv_tests.c"
            run_cmd([sys.executable, str(adapter / "build.py"),
                     str(args.riscv_tests.resolve()), str(guest_c)], env=env)
            generated_c.append(guest_c)
            inc_dirs.append(adapter)

        srcs = collect_sources(generated_c, target)
        cflags = list(target.cflags)
        if not target.baremetal:
            if args.sanitize:
                cflags.extend(("-O1", SANITIZERS, "-fno-sanitize-recover=all",
                               "-fno-omit-frame-pointer", "-D__COFF_DOLLAR_SECTIONS__"))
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

        objs = compile_sources(cc_path, srcs, obj_dir, inc_dirs, cflags, args.jobs, env)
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
                generate_coverage_report(build_dir, obj_dir, env, args.coverage_min_lines)
        else:
            print(f"\n=== [4/4] Cross-compile output summary ({target.name}) ===", flush=True)
            if target.size_tool:
                size_bin = shutil.which(target.size_tool, path=env["PATH"])
                if size_bin:
                    run_cmd([size_bin, str(out_path)], env=env)
        succeeded = True
        return 0
    finally:
        if installed_platform and (not args.keep_platform) and target.platform_toml:
            try:
                run_cmd([sys.executable, "scripts/cli.py", "platform", "uninstall",
                         "-i", target.platform_toml], env=env)
            except (SystemExit, OSError) as exc:
                if succeeded:
                    raise
                print(f"[ci] ERROR: platform cleanup also failed: {exc}", file=sys.stderr)


def main() -> int:
    args = parse_args()
    if not args.skip_scripts:
        print("\n=== [1/4] Host CLI unit tests ===", flush=True)
        run_cmd([sys.executable, "-m", "unittest", "discover", "-s", "scripts/tests", "-v"])
        if args.only_scripts:
            return 0
    return run_target(args)


if __name__ == "__main__":
    raise SystemExit(main())
