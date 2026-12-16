"""Compile representative CH32 and Zynq-7000 platform objects."""

import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
CH32 = {
    "ch32v003": ("ch32v003", "4e1b7437ada5d3ae8831a6f4b811a6320e4e23c7",
                 "CH32V00X", "rv32ec", "ilp32e"),
    "ch32v203": ("ch32v20x", "b375bbbc7dfe8642d6fb7c17e6d3207ee1c3c9c1",
                 "CH32V20X", "rv32imac", "ilp32"),
    "ch32v307": ("ch32v307", "8b3699d9e4eafc3102e382b74266a1165a2bb584",
                 "CH32V30X", "rv32imafc", "ilp32f"),
}
# AMD/Xilinx embeddedsw release xilinx_v2023.2.
ZYNQ_REVISION = "c9a0ee31b2a14cbcfcb56ca369037319b4ad4847"


def checkout_headers(directory, url, revision, includes):
    """Materialize selected SDK headers from the shared verified cache."""
    from ci.sdk_cache import headers

    headers(directory, url, revision, tuple(includes))
    return [directory / path for path in includes]


def ch32_setup(work, target, upstream):
    repo, revision, family, arch, abi = CH32[target]
    evt = "EVT/EXAM"
    includes = checkout_headers(work / "evt",
                                f"https://github.com/openwch/{repo}.git",
                                "HEAD" if upstream else revision, (
                                    f"{evt}/SRC/Core",
                                    f"{evt}/SRC/Peripheral/inc",
                                    f"{evt}/SRC/Debug",
                                    f"{evt}/GPIO/GPIO_Toggle/User",
                                ))
    # The pinned V307 EVT header selects CH32V30x_D8C itself.
    flags = [f"-march={arch}_zicsr_zifencei", f"-mabi={abi}",
             "-Werror=attributes"]
    driver_sources = ("gpio/gpio", "uart/uart", "flash/flash", "wdt/wdt",
                      "wdt/wwdg")
    enabled = [family, "ICACHE", "CH32_DEBUG_OUTPUT", "DRIVER_UART_STREAM",
               "TRACE"]
    if target != "ch32v003":
        driver_sources += ("eth/eth",)
        enabled.append("DRIVER_ETH_STREAM")
    if target == "ch32v203":
        flags.append("-DCH32V20x_D8")
        driver_sources += ("tmr/tmr",)
    return includes, flags, driver_sources, enabled


def zynq_setup(work, upstream):
    standalone = "lib/bsp/standalone/src"
    drivers = "XilinxProcessorIPLib/drivers"
    includes = checkout_headers(work / "embeddedsw",
                                "https://github.com/Xilinx/embeddedsw.git",
                                "HEAD" if upstream else ZYNQ_REVISION, (
                                    "lib/sw_apps/zynq_fsbl/misc/zed",
                                    f"{standalone}/common",
                                    f"{standalone}/arm/cortexa9",
                                    f"{standalone}/arm/common",
                                    f"{standalone}/arm/common/gcc",
                                    *(f"{drivers}/{name}/src" for name in
                                      ("common", "scugic", "scutimer", "uartps",
                                       "gpiops", "ttcps", "scuwdt", "xadcps")),
                                ))
    flags = ["-mcpu=cortex-a9", "-marm", "-mfpu=vfpv3", "-mfloat-abi=hard"]
    driver_sources = ("gpio/gpio", "tmr/tmr", "wdt/wdt", "adc/adc")
    enabled = ["TRACE"]
    return includes, flags, driver_sources, enabled


def compile_platform(cc, target, work, upstream, jobs=None):
    from ci.build import compile_objects

    if target in CH32:
        includes, flags, driver_sources, enabled = ch32_setup(work, target,
                                                              upstream)
        platform_name = "CH32"
        fixture_dir = "ch32"
    else:
        includes, flags, driver_sources, enabled = zynq_setup(work, upstream)
        platform_name = "ZYNQ7000"
        fixture_dir = "zynq7000"

    if os.environ.get("MRX_CI_PROGRESS"):
        print("[ci] Progress: Generating configuration", flush=True)
    enabled.extend(
        ("PLATFORM", platform_name, "CLOCK_HIRES", "IRQ", "IRQ_DEFER",
         "DRIVER"))
    enabled.extend(f"DRIVER_{name.upper()}" for name in
                   sorted({source.split("/")[0] for source in driver_sources}))
    config = work / ".config"
    config.write_text("".join(f"CONFIG_MR_USE_{name}=y\n" for name in enabled)
                      + "# CONFIG_MR_USE_TEST is not set\n", encoding="utf-8")
    generated = work / "mrX"
    generated.mkdir()
    fixture = Path(__file__).resolve().parent / fixture_dir / f"{target}.hts"
    cli = [sys.executable, "scripts"]
    subprocess.run([*cli, "kconfig", "--no-ui", "-k", "Kconfig", "-c", config,
                    "-o", generated / "mr_config.h"], cwd=ROOT, check=True,
                   timeout=60)
    actual = (generated / "mr_config.h").read_text(encoding="utf-8")
    missing = set(enabled) - set(
        re.findall(r"^#define MR_USE_(\w+)\b", actual, re.M))
    if missing:
        raise RuntimeError(
            f"Kconfig disabled requested options: {', '.join(sorted(missing))}")
    subprocess.run([*cli, "htc", "--no-cpp", "-i", fixture, "-o",
                    generated / "mr_hardgen.h"],
                   cwd=ROOT, check=True, timeout=60)

    flags.extend(
        ("-std=gnu11", "-Os", "-Wall", "-Wextra", "-ftrack-macro-expansion=0",
         "-I", work, "-I", ROOT / "include"))
    for include in includes:
        flags.extend(("-isystem", include))
    platform = Path("platform")
    sources = [platform / "platform.c"]
    sources.extend(path.relative_to(ROOT) for path in
                   sorted((ROOT / platform / "port").glob("*.c")))
    sources.extend(
        platform / "drivers" / f"{source}.c" for source in driver_sources)

    return compile_objects(ROOT, work, cc, flags, sources, target, jobs)


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    """Parse arguments for one CH32 or Zynq compile job."""
    from ci.build import add_jobs_argument

    parser = argparse.ArgumentParser(description=__doc__)
    add_jobs_argument(parser)
    parser.add_argument("target", choices=(*CH32, "zed"))
    parser.add_argument("--cc", help="cross compiler executable")
    parser.add_argument("--upstream-sdk", action="store_true",
                        help="Compile against the official SDK repository's default branch HEAD")
    return parser.parse_args(argv)


def _run_job(argv: list[str]) -> int:
    """Install and compile the selected platform in its private workspace."""
    from ci.sdk_cache import SDKError

    args = parse_args(argv)
    ch32 = args.target in CH32
    cc = args.cc or ("riscv-none-elf-gcc" if ch32 else "arm-none-eabi-gcc")
    platform = "wch/ch32" if ch32 else "xilinx/zynq7000"
    try:
        if os.environ.get("MRX_CI_PROGRESS"):
            print("[ci] Progress: Installing platform", flush=True)
        subprocess.run([
            sys.executable, "scripts", "platform", "install",
            "-i", f"arch/{platform}/install.toml",
        ], cwd=ROOT, check=True, timeout=60)
        with TemporaryDirectory(prefix=f"{args.target}-",
                                dir=os.environ.get("RUNNER_TEMP")) as directory:
            return 0 if compile_platform(
                cc, args.target, Path(directory), args.upstream_sdk, args.jobs) else 1
    except SDKError as exc:
        raise SystemExit(f"[ci] ERROR: {args.target} SDK: {exc}") from None
    except subprocess.TimeoutExpired as exc:
        raise SystemExit(
            f"{args.target}: command timed out after {exc.timeout}s: {exc.cmd}"
        ) from exc


def main(argv: list[str] | None = None) -> int:
    """Run one vendor compile job without modifying the source checkout."""
    from ci.workspace import invoke_job, isolated_workspace

    argv = list(sys.argv[1:] if argv is None else argv)
    args = parse_args(argv)
    from ci.install import cached_env
    from ci.sdk_cache import cache_environment
    from ci.toolchain import ToolchainError, discover

    try:
        toolchain = discover(
            "ch32" if args.target in CH32 else "arm-none-eabi", args.cc,
            base=cached_env(ROOT, dict(os.environ)))
    except ToolchainError as exc:
        raise SystemExit(f"[ci] ERROR: {exc}") from exc
    argv.extend(("--cc", toolchain.compiler))
    env = cache_environment(ROOT, toolchain.env)
    with isolated_workspace(ROOT) as workspace:
        return invoke_job(workspace, "ci.platforms.compile", argv,
                          env=env)


if __name__ == "__main__":
    sys.path.insert(0, str(ROOT))
    raise SystemExit(main())
