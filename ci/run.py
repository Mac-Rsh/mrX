#!/usr/bin/env python3
"""mrX local & CI multi-target test & cross-compilation runner."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
from dataclasses import dataclass
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parent.parent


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
        default_config="ci/win_test.config",
        platform_toml="arch/win/install.toml",
        baremetal=False,
        cflags=("-O0", "-g", "-Wall", "-Wextra", "-Wno-sign-compare",
                "-Wno-unused-parameter"),
        ldflags=("-lws2_32",),
        output_name="mrx_ci_test.exe",
        run_tests=True,
    ),
    "win32": TargetSpec(
        name="win32",
        default_cc="gcc",
        default_config="ci/win32_test.config",
        platform_toml="arch/win/install.toml",
        baremetal=False,
        cflags=("-O0", "-g", "-Wall", "-Wextra", "-Wno-sign-compare",
                "-Wno-unused-parameter"),
        ldflags=("-lws2_32",),
        output_name="mrx_ci_test.exe",
        run_tests=True,
    ),
    "arm-none-eabi": TargetSpec(
        name="arm-none-eabi",
        default_cc="arm-none-eabi-gcc",
        default_config="ci/baremetal_test.config",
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
        default_config="ci/baremetal_test.config",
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
            cwd: Path = ROOT, capture: bool = False) -> subprocess.CompletedProcess[str]:
    print(f"[ci] $ {' '.join(cmd)}", flush=True)
    res = subprocess.run(
        cmd,
        cwd=str(cwd),
        env=env,
        text=True,
        capture_output=capture,
    )
    if res.returncode != 0:
        if capture:
            if res.stdout:
                print(res.stdout, end="")
            if res.stderr:
                print(res.stderr, end="", file=sys.stderr)
        raise SystemExit(res.returncode)
    return res


def prepare_toolchain_env(cc_arg: str, target: TargetSpec) -> tuple[str, str | None, dict[str, str]]:
    env = os.environ.copy()
    cc_path = shutil.which(cc_arg)
    if not cc_path and not target.baremetal:
        candidates = (
            (r"C:\msys64\mingw32\bin\gcc.exe",)
            if target.name == "win32"
            else (
                r"C:\msys64\ucrt64\bin\gcc.exe",
                r"C:\msys64\mingw64\bin\gcc.exe",
            )
        )
        for candidate in candidates:
            if Path(candidate).is_file():
                cc_path = candidate
                break
    if not cc_path:
        raise SystemExit(f"[ci] ERROR: compiler '{cc_arg}' not found in PATH")

    cc_dir = str(Path(cc_path).resolve().parent)
    env["PATH"] = cc_dir + os.pathsep + env.get("PATH", "")

    ld_path: str | None = None
    if not target.baremetal:
        ld_path = shutil.which("ld", path=cc_dir) or shutil.which("ld", path=env["PATH"])
        if not ld_path:
            raise SystemExit("[ci] ERROR: GNU 'ld' not found alongside gcc")
    return cc_path, ld_path, env


def export_default_ld_script(ld_path: str, out_lds: Path,
                             env: dict[str, str]) -> None:
    res = run_cmd([ld_path, "--verbose"], env=env, capture=True)
    lines = res.stdout.splitlines()
    sep_indices = [i for i, line in enumerate(lines) if line.startswith("==========")]
    if len(sep_indices) < 2:
        raise SystemExit("[ci] ERROR: failed to parse default linker script from 'ld --verbose'")
    script_body = "\n".join(lines[sep_indices[0] + 1 : sep_indices[1]]) + "\n"
    out_lds.parent.mkdir(parents=True, exist_ok=True)
    out_lds.write_text(script_body, encoding="utf-8")


def collect_sources(generated_c: list[Path], target: TargetSpec) -> list[Path]:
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
        srcs.append(ROOT / "ci" / "baremetal_stub.c")
    else:
        srcs.append(ROOT / "ci" / "win_sim_test.c")
        srcs.append(ROOT / "ci" / "main.c")

    # Deduplicate preserving order
    seen: set[Path] = set()
    unique: list[Path] = []
    for p in srcs:
        rp = p.resolve()
        if rp not in seen:
            seen.add(rp)
            unique.append(p)
    return unique


def compile_one(cc: str, src: Path, obj_dir: Path, inc_dirs: list[Path],
                cflags: list[str], env: dict[str, str]) -> tuple[Path, Path, int, str]:
    rel = str(src.resolve())
    digest = hashlib.sha1(rel.encode("utf-8")).hexdigest()[:10]
    obj = obj_dir / f"{src.stem}_{digest}.o"
    cmd = [cc, "-c", *cflags]
    for inc in inc_dirs:
        cmd.extend(["-I", str(inc)])
    cmd.extend([str(src), "-o", str(obj)])
    res = subprocess.run(cmd, cwd=str(ROOT), env=env, text=True,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return src, obj, res.returncode, res.stdout


def main() -> int:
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
    parser.add_argument("--skip-scripts", action="store_true",
                        help="Skip Python scripts/tests")
    parser.add_argument("--only-scripts", action="store_true",
                        help="Only run Python scripts/tests")
    parser.add_argument("--keep-platform", action="store_true",
                        help="Keep installed platform/ files after run")
    parser.add_argument("--pthread", action="store_true", default=True,
                        help="Enable MR_USE_TEST_PTHREAD concurrency tests (host only, default: on)")
    parser.add_argument("--no-pthread", dest="pthread", action="store_false",
                        help="Disable MR_USE_TEST_PTHREAD concurrency tests")
    parser.add_argument("--coverage", action="store_true",
                        help="Enable gcov/gcovr C code coverage (host targets only)")
    parser.add_argument("--suite", help="Run a single MR_TEST suite")
    parser.add_argument("--case", nargs=2, metavar=("SUITE", "NAME"),
                        help="Run a single MR_TEST case")
    args = parser.parse_args()

    # 1. Host Python CLI tests
    if not args.skip_scripts:
        print("\n=== [1/4] Host CLI unit tests ===", flush=True)
        run_cmd([sys.executable, "-m", "unittest", "discover", "-s", "scripts/tests", "-v"])
        if args.only_scripts:
            return 0

    target = TARGETS[args.target]
    if args.coverage and target.baremetal:
        raise SystemExit(f"[ci] ERROR: --coverage is not supported for bare-metal target '{target.name}'")
    cc_arg = args.cc or target.default_cc
    config_rel = args.config or target.default_config
    build_rel = args.build_dir or f"build/ci/{target.name}"

    cc_path, ld_path, env = prepare_toolchain_env(cc_arg, target)
    build_dir = (ROOT / build_rel).resolve()
    gen_inc = build_dir / "include"
    obj_dir = build_dir / "obj"
    obj_dir.mkdir(parents=True, exist_ok=True)
    # Keep compiler temporary files inside build_dir for sandbox compatibility
    tmp_dir = build_dir / "tmp"
    tmp_dir.mkdir(parents=True, exist_ok=True)
    env["TMP"] = str(tmp_dir)
    env["TEMP"] = str(tmp_dir)

    platform_was_installed = (ROOT / "platform" / "platform.c").is_file()
    installed_platform = False

    try:
        print(f"\n=== [2/4] Prepare target '{target.name}' headers & linker script ===", flush=True)
        if target.platform_toml and not platform_was_installed:
            run_cmd([sys.executable, "scripts/cli.py", "platform", "install",
                     "-i", target.platform_toml], env=env)
            installed_platform = True

        # Copy config preset into build_dir so kconfig does not dirty repo root
        cfg_copy = build_dir / ".config"
        shutil.copyfile(ROOT / config_rel, cfg_copy)

        run_cmd([
            sys.executable, "scripts/cli.py", "kconfig", "--no-ui",
            "-c", str(cfg_copy),
            "-o", str(gen_inc / "mrX" / "mr_config.h"),
        ], env=env)

        run_cmd([
            sys.executable, "scripts/cli.py", "htc",
            "-i", "test/drivers/fixtures/driver.hts",
            "-o", str(gen_inc / "mrX" / "mr_hardgen.h"),
            "--no-cpp",
        ], env=env)

        rpc_idl_c = build_dir / "rpc_idl.c"
        run_cmd([
            sys.executable, "scripts/cli.py", "rpc-idl",
            "-i", "test/modules/rpc/rpc.idl",
            "-o", str(gen_inc / "mrX" / "modules" / "rpc" / "mr_rpc_idl.h"),
            "-c", str(rpc_idl_c),
            "--no-cpp",
        ], env=env)

        lds_path = build_dir / f"{target.name}.lds"
        if target.baremetal:
            shutil.copyfile(ROOT / "ci" / "baremetal.lds", lds_path)
        else:
            assert ld_path is not None
            export_default_ld_script(ld_path, lds_path, env)

        run_cmd([
            sys.executable, "scripts/cli.py", "sections",
            "-i", str(lds_path),
        ], env=env)

        print(f"\n=== [3/4] Compile & link '{target.name}' ===", flush=True)
        srcs = collect_sources([rpc_idl_c], target)
        inc_dirs = [gen_inc, ROOT / "include"]
        cflags = list(target.cflags)
        picolibc_inc = Path("/usr/lib/picolibc/riscv64-unknown-elf/include")
        if target.name == "riscv32" and picolibc_inc.is_dir():
            cflags.extend(["-isystem", str(picolibc_inc)])
        use_pthread = args.pthread and not target.baremetal
        if use_pthread:
            cflags.append("-DMR_USE_TEST_PTHREAD")
        if args.coverage:
            for gcda in obj_dir.glob("*.gcda"):
                gcda.unlink()
            cflags.extend(["--coverage", "-fprofile-update=atomic"])

        objs: list[Path] = []
        failed = False
        print(f"[ci] Compiling {len(srcs)} translation units with {args.jobs} jobs...", flush=True)
        with ThreadPoolExecutor(max_workers=args.jobs) as pool:
            futs = [
                pool.submit(compile_one, cc_path, s, obj_dir, inc_dirs, cflags, env)
                for s in srcs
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

        if failed:
            return 1

        out_path = build_dir / target.output_name
        # Use response file to stay well under Windows command-line length limits
        rsp_path = build_dir / "link.rsp"
        rsp_lines = [str(o).replace("\\", "/") for o in sorted(objs)]
        rsp_path.write_text("\n".join(rsp_lines) + "\n", encoding="utf-8")

        link_cmd = [
            cc_path,
            f"@{rsp_path}",
            f"-Wl,-T,{lds_path}",
            *target.ldflags,
        ]
        if use_pthread:
            link_cmd.append("-lpthread")
        if args.coverage:
            link_cmd.append("--coverage")
        link_cmd.extend(["-o", str(out_path)])
        run_cmd(link_cmd, env=env)

        if target.run_tests:
            print("\n=== [4/4] Run full mrX C test suite ===", flush=True)
            test_cmd = [str(out_path)]
            if args.case:
                test_cmd.extend(args.case)
            elif args.suite:
                test_cmd.append(args.suite)
            run_cmd(test_cmd, env=env, cwd=build_dir)
            if args.coverage:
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
                run_cmd(gcovr_cmd, env=env)
        else:
            print(f"\n=== [4/4] Cross-compile output summary ({target.name}) ===", flush=True)
            if target.size_tool:
                size_bin = shutil.which(target.size_tool, path=env["PATH"])
                if size_bin:
                    run_cmd([size_bin, str(out_path)], env=env)
        return 0
    finally:
        if installed_platform and (not args.keep_platform) and target.platform_toml:
            subprocess.run(
                [sys.executable, "scripts/cli.py", "platform", "uninstall",
                 "-i", target.platform_toml, "--force"],
                cwd=str(ROOT),
                env=env,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )


if __name__ == "__main__":
    raise SystemExit(main())
