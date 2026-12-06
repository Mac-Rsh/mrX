"""Compile representative CH32 and Zynq-7000 platform objects."""

import argparse
from concurrent.futures import ThreadPoolExecutor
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
    print(f"Fetching SDK: {url} ({revision})", flush=True)
    directory.mkdir()

    def git(*args, timeout=15):
        return subprocess.check_output(["git", *args], cwd=directory, text=True,
                                       timeout=timeout).strip()

    git("init", "--quiet")
    git("remote", "add", "origin", url)
    git("fetch", "--quiet", "--depth=1", "--filter=blob:none", "origin", revision, timeout=300)
    print(f"SDK: {url} at {git('rev-parse', 'FETCH_HEAD')}", flush=True)
    git("sparse-checkout", "set", "--no-cone", *(f"/{path}/*.h" for path in includes))
    git("checkout", "--quiet", "--detach", "FETCH_HEAD", timeout=300)
    return [directory / path for path in includes]


def ch32_setup(work, target, upstream):
    repo, revision, family, arch, abi = CH32[target]
    evt = "EVT/EXAM"
    includes = checkout_headers(work / "evt", f"https://github.com/openwch/{repo}.git",
                                "HEAD" if upstream else revision, (
        f"{evt}/SRC/Core", f"{evt}/SRC/Peripheral/inc", f"{evt}/SRC/Debug",
        f"{evt}/GPIO/GPIO_Toggle/User",
    ))
    # The pinned V307 EVT header selects CH32V30x_D8C itself.
    flags = [f"-march={arch}_zicsr_zifencei", f"-mabi={abi}", "-Werror=attributes"]
    driver_sources = ("gpio/gpio", "uart/uart", "flash/flash", "wdt/wdt", "wdt/wwdg")
    enabled = [family, "ICACHE", "CH32_DEBUG_OUTPUT", "DRIVER_UART_STREAM"]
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
    includes = checkout_headers(work / "embeddedsw", "https://github.com/Xilinx/embeddedsw.git",
                                "HEAD" if upstream else ZYNQ_REVISION, (
        "lib/sw_apps/zynq_fsbl/misc/zed", f"{standalone}/common",
        f"{standalone}/arm/cortexa9", f"{standalone}/arm/common", f"{standalone}/arm/common/gcc",
        *(f"{drivers}/{name}/src" for name in
          ("common", "scugic", "scutimer", "uartps", "gpiops", "ttcps", "scuwdt", "xadcps")),
    ))
    flags = ["-mcpu=cortex-a9", "-marm", "-mfpu=vfpv3", "-mfloat-abi=hard"]
    driver_sources = ("gpio/gpio", "tmr/tmr", "wdt/wdt", "adc/adc")
    enabled = ["MODULE", "MODULE_XTRACE", "MODULE_XTRACE_PROTO_CTF", "TRACE"]
    return includes, flags, driver_sources, enabled


def compile_platform(cc, target, work, upstream):
    if target in CH32:
        includes, flags, driver_sources, enabled = ch32_setup(work, target, upstream)
        platform_name = "CH32"
        fixture_dir = "ch32"
    else:
        includes, flags, driver_sources, enabled = zynq_setup(work, upstream)
        platform_name = "ZYNQ7000"
        fixture_dir = "zynq7000"

    enabled.extend(("PLATFORM", platform_name, "CLOCK_HIRES", "IRQ", "IRQ_DEFER", "DRIVER"))
    enabled.extend(f"DRIVER_{name.upper()}" for name in
                   sorted({source.split("/")[0] for source in driver_sources}))
    config = work / ".config"
    config.write_text("".join(f"CONFIG_MR_USE_{name}=y\n" for name in enabled)
                      + "# CONFIG_MR_USE_TEST is not set\n", encoding="utf-8")
    generated = work / "mrX"
    generated.mkdir()
    fixture = Path(__file__).resolve().parent / fixture_dir / f"{target}.hts"
    cli = [sys.executable, "scripts/cli.py"]
    subprocess.run([*cli, "kconfig", "--no-ui", "-k", "Kconfig", "-c", config,
                     "-o", generated / "mr_config.h"], cwd=ROOT, check=True, timeout=60)
    actual = (generated / "mr_config.h").read_text(encoding="utf-8")
    missing = set(enabled) - set(re.findall(r"^#define MR_USE_(\w+)\b", actual, re.M))
    if missing:
        raise RuntimeError(f"Kconfig disabled requested options: {', '.join(sorted(missing))}")
    subprocess.run([*cli, "htc", "--no-cpp", "-i", fixture, "-o", generated / "mr_hardgen.h"],
                    cwd=ROOT, check=True, timeout=60)

    flags.extend(("-std=gnu11", "-Os", "-Wall", "-Wextra", "-ftrack-macro-expansion=0",
                  "-I", work, "-I", ROOT / "include"))
    for include in includes:
        flags.extend(("-isystem", include))
    platform = Path("platform")
    sources = [platform / "platform.c"]
    sources.extend(path.relative_to(ROOT) for path in sorted((ROOT / platform / "port").glob("*.c")))
    sources.extend(platform / "drivers" / f"{source}.c" for source in driver_sources)

    def compile_one(source):
        obj = (work / source).with_suffix(".o")
        obj.parent.mkdir(parents=True, exist_ok=True)
        command = [cc, *flags, "-c", source, "-o", obj]
        try:
            result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=180)
        except subprocess.TimeoutExpired as exc:
            result = subprocess.CompletedProcess(command, 1, "",
                                                 f"Compilation timed out after {exc.timeout}s\n")
        return source, result

    with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 1)) as pool:
        results = list(pool.map(compile_one, sources))
    for source, result in results:
        print(f"{'FAIL' if result.returncode else 'PASS'} {source}")
        print(result.stdout + result.stderr, end="")
    passed = sum(result.returncode == 0 for _, result in results)
    print(f"{passed}/{len(results)} {target} platform objects compiled")
    return passed == len(results)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=(*CH32, "zed"))
    parser.add_argument("--cc", help="cross compiler executable")
    parser.add_argument("--upstream-sdk", action="store_true",
                        help="Compile against the official SDK repository's default branch HEAD")
    args = parser.parse_args()
    cc = args.cc or ("riscv-none-elf-gcc" if args.target in CH32 else "arm-none-eabi-gcc")
    try:
        with TemporaryDirectory(prefix=f"{args.target}-", dir=os.environ.get("RUNNER_TEMP")) as directory:
            sys.exit(0 if compile_platform(cc, args.target, Path(directory), args.upstream_sdk) else 1)
    except subprocess.TimeoutExpired as exc:
        sys.exit(f"{args.target}: command timed out after {exc.timeout}s: {exc.cmd}")
