"""Compile STM32 platform objects against the matching official SDK headers."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parents[3]
FIXTURES = Path(__file__).resolve().parent
ST = "https://github.com/STMicroelectronics"
# Cube release, immutable Cube revision, CPU, device macro suffix, and fixture options.
CHIPS = {
    "f103": ("v1.8.7", "d12e75247d5bcedc734f829b394517ab4c2726e3", "cortex-m3", "xB",
             "GPIO DMA WDT", ""),
    "f407": ("v1.28.1", "83778d5c95cb01695c7facbf095db3ab445532ea", "cortex-m4", "xx",
             "GPIO DMA UART SPI I2C TMR PWM ADC DAC WDT", "UART_STREAM SPI_STREAM ADC_STREAM DAC_STREAM"),
    "h563": ("v1.7.0", "4e039436d8561003a1d88b78a1520f3f81eadd24", "cortex-m33", "xx",
             "GPIO DMA UART SPI FLASH ETH", "UART_STREAM SPI_STREAM ETH_STREAM"),
    "h743": ("v1.12.1", "f5c0b7a2b1f6eb26fde150f72edb2d7deb647066", "cortex-m7", "xx",
             "GPIO", ""),
}
CACHE = {"h563": ("DCACHE", "ICACHE"), "h743": ("DCACHE", "ICACHE")}
HAL_MODULES = {
    "GPIO": "GPIO", "DMA": "DMA", "UART": "UART", "SPI": "SPI", "I2C": "I2C",
    "TMR": "TIM", "PWM": "TIM", "ADC": "ADC", "DAC": "DAC", "WDT": "IWDG",
    "ETH": "ETH", "FLASH": "FLASH",
}


def git(directory, *args, timeout=15):
    return subprocess.check_output(["git", "-C", str(directory), *args],
                                   text=True, timeout=timeout).strip()


def headers(directory, url, revision, include):
    directory.mkdir()
    git(directory, "init", "--quiet")
    git(directory, "remote", "add", "origin", url)
    git(directory, "fetch", "--quiet", "--depth=1", "--filter=blob:none", "origin", revision,
        timeout=300)
    print(f"SDK: {url} at {git(directory, 'rev-parse', 'FETCH_HEAD')}", flush=True)
    git(directory, "sparse-checkout", "set", "--no-cone", f"/{include}/**/*.h")
    git(directory, "checkout", "--quiet", "--detach", "FETCH_HEAD", timeout=300)
    return directory / include


def sdk_headers(work, family, revision):
    cube = work / "cube"
    core = headers(cube, f"{ST}/STM32Cube{family}.git", revision, "Drivers/CMSIS/Include")
    includes = [core]
    for name, path, folder in (
        ("hal", f"Drivers/STM32{family}xx_HAL_Driver", "Inc"),
        ("device", f"Drivers/CMSIS/Device/ST/STM32{family}xx", "Include"),
    ):
        mode, kind, commit = git(cube, "ls-tree", "HEAD", "--", path).split("\t")[0].split()
        if (mode, kind) != ("160000", "commit"):
            raise RuntimeError(f"Expected a Cube submodule at {path}")
        url = git(cube, "config", "--blob", "HEAD:.gitmodules", "--get",
                  f"submodule.{path}.url")
        includes.append(headers(work / name, url, commit, folder))
    return includes


def compile_platform(chip, cc, work, upstream):
    version, revision, cpu, suffix, driver_list, stream_list = CHIPS[chip]
    family = chip[:2].upper()
    drivers = driver_list.split()
    streams = stream_list.split()
    if upstream:
        version, revision = "default branch", "HEAD"
    print(f"STM32{chip.upper()}: STM32Cube{family} {version} ({revision})", flush=True)
    includes = sdk_headers(work, family, revision)
    gen = work / "mrX"
    gen.mkdir()
    hal_name = f"stm32{family.lower()}xx_hal"
    config = work / ".config"
    enabled = [
        "CLOCK_HIRES", "IRQ", "IRQ_DEFER", "TRACE", "MODULE", "MODULE_XTRACE",
        "MODULE_XTRACE_PROTO_CTF", "DRIVER",
        *(f"DRIVER_{driver}" for driver in drivers + streams), *CACHE.get(chip, ()),
    ]
    config.write_text("".join(f"CONFIG_MR_USE_{option}=y\n" for option in enabled)
                      + f'CONFIG_MR_CFG_STM32_HAL_HEADER="{hal_name}.h"\n'
                      + "# CONFIG_MR_USE_TEST is not set\n", encoding="utf-8")

    def generate(*args):
        subprocess.run([sys.executable, "scripts/cli.py", *args], cwd=ROOT, check=True, timeout=60)

    generate("kconfig", "--no-ui", "-k", "Kconfig", "-c", config, "-o", gen / "mr_config.h")
    generate("htc", "--no-cpp", "-i", FIXTURES / f"{chip}.hts", "-o", gen / "mr_hardgen.h")
    actual = (gen / "mr_config.h").read_text(encoding="utf-8")
    missing = set(["STM32", *enabled]) - set(re.findall(r"^#define MR_USE_(\w+)\b", actual, re.M))
    if missing:
        raise RuntimeError(f"Kconfig disabled requested options: {', '.join(sorted(missing))}")

    modules = {"CORTEX", "RCC", "FLASH", "PWR", *(HAL_MODULES[driver] for driver in drivers),
               *CACHE.get(chip, ())}
    hal_config = (includes[1] / f"{hal_name}_conf_template.h").read_text(encoding="utf-8")
    hal_config = re.sub(r"^#define\s+HAL_(\w+)_MODULE_ENABLED\b[^\n]*",
                        lambda match: match[0] if match[1] in modules else "",
                        hal_config, flags=re.M)
    if "ETH" in modules:
        hal_config, count = re.subn(r"^(#define\s+USE_HAL_ETH_REGISTER_CALLBACKS\s+)0U?\b",
                                    r"\g<1>1U", hal_config, flags=re.M)
        if count != 1:
            raise RuntimeError("HAL configuration template did not enable Ethernet callbacks")
    (work / f"{hal_name}_conf.h").write_text(hal_config, encoding="utf-8")

    flags = [
        f"-mcpu={cpu}", "-mthumb", f"-DSTM32{chip.upper()}{suffix}", "-DUSE_HAL_DRIVER",
        "-std=gnu11", "-Os", "-Wall", "-Wextra", "-ftrack-macro-expansion=0",
        "-I", work, "-I", ROOT / "include", "-include", FIXTURES / "board.h",
    ]
    for include in includes:
        flags.extend(("-isystem", include))
    platform = ROOT / "platform"
    sources = sorted(platform.glob("*.c")) + sorted((platform / "port").glob("*.c"))
    sources += [platform / "drivers" / driver.lower() / f"{driver.lower()}.c"
                for driver in drivers]

    def compile_one(source):
        relative = source.relative_to(ROOT)
        obj = (work / relative).with_suffix(".o")
        obj.parent.mkdir(parents=True, exist_ok=True)
        command = [cc, *flags, "-c", relative, "-o", obj]
        try:
            result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=180)
        except subprocess.TimeoutExpired as exc:
            result = subprocess.CompletedProcess(command, 1, "",
                                                 f"Compilation timed out after {exc.timeout}s\n")
        return relative, result

    with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 1)) as pool:
        results = list(pool.map(compile_one, sources))
    for path, result in results:
        print(f"{'FAIL' if result.returncode else 'PASS'} {path}")
        print(result.stdout + result.stderr, end="")
    passed = sum(result.returncode == 0 for _, result in results)
    print(f"{passed}/{len(results)} STM32 platform objects compiled")
    return passed == len(results)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("chip", choices=CHIPS)
    parser.add_argument("--cc", default="arm-none-eabi-gcc")
    parser.add_argument("--upstream-sdk", action="store_true",
                        help="Compile against the official Cube default branch HEAD and its submodules")
    args = parser.parse_args()
    if not (ROOT / "include/mrX/platform/mr_stm32_tim.h").is_file():
        parser.error("install arch/st/stm32/install.toml before compiling")
    try:
        with TemporaryDirectory(prefix=f"stm32-{args.chip}-", dir=os.environ.get("RUNNER_TEMP")) as directory:
            sys.exit(0 if compile_platform(args.chip, args.cc, Path(directory), args.upstream_sdk) else 1)
    except subprocess.TimeoutExpired as exc:
        sys.exit(f"{args.chip}: command timed out after {exc.timeout}s: {exc.cmd}")
