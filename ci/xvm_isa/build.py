"""Build pinned upstream ISA tests as XVM ROM and RAM fixtures."""

import argparse
from pathlib import Path
import re
import subprocess


HERE = Path(__file__).resolve().parent
REVISION = "9117a35d5a906a1380d50d4d6b87be5e6d29be82"
SKIPS = {
    ("rv32ui", "fence_i"): "self-modifying code requires instruction fetch from RAM",
    ("rv32ui", "ma_data"): "XVM traps on misaligned data accesses",
}


def run(*args):
    return subprocess.run(args, check=True, timeout=60)


def makefrag_tests(isa, suite):
    makefrag = (isa / suite / "Makefrag").read_text(encoding="utf-8")
    definition = re.search(rf"^{suite}_sc_tests\s*=\s*(.*(?:\n[ \t]+.*)*)",
                           makefrag, re.MULTILINE)
    if definition is None:
        raise ValueError(f"Missing test list for {suite}")
    return definition[1].replace("\\", "").split()


def compressed_source(isa, output):
    # Keep the test instructions in ROM; move the inline writable fixture to RAM.
    # The next .align 12 keeps the page-crossing fetch at the same address.
    source = (isa / "rv64uc" / "rvc.S").read_text(encoding="utf-8")
    start = "        .align 3; \\\n        data: \\\n"
    end = "        .align 12; \\\n"
    if source.count(start) != 1 or source.count(end) != 1:
        raise ValueError("Unexpected upstream RVC fixture layout")
    first = source.index(start)
    last = source.index(end, first)
    fixture = source[first:last].replace("; \\\n", "\n")
    source = source[:first] + source[last:] + "\n.data\n" + fixture
    output.write_text(source, encoding="utf-8")
    return output


def c_array(name, contents):
    lines = ["    " + ", ".join(f"0x{byte:02x}" for byte in contents[i:i + 16]) + ","
             for i in range(0, len(contents), 16)]
    return f"static const mr_uint8_t {name}[] = {{\n" + "\n".join(lines) + "\n};\n"


def build(checkout, generated):
    revision = subprocess.check_output(
        ["git", "-C", checkout, "rev-parse", "HEAD"], text=True, timeout=30).strip()
    if revision != REVISION:
        raise ValueError(f"riscv-tests revision is {revision}; expected {REVISION}")

    isa = checkout / "isa"
    work = generated.parent
    cases = ['#include "runner.h"\n']
    for suite in ("rv32ui", "rv32um", "rv32uc"):
        for test in makefrag_tests(isa, suite):
            if (suite, test) in SKIPS:
                print(f"[  SKIPPED ] {suite}.{test}: {SKIPS[suite, test]}", flush=True)
                continue
            name = f"{suite}_{test}"
            source = isa / suite / f"{test}.S"
            if suite == "rv32uc":
                source = compressed_source(isa, work / "rvc.S")
            elf = work / f"{name}.elf"
            rom = work / f"{name}.rom"
            ram = work / f"{name}.ram"
            march = "rv32ic" if suite == "rv32uc" else "rv32im_zifencei_ztso"
            run("riscv64-unknown-elf-gcc", f"-march={march}", "-mabi=ilp32",
                "-nostdlib", "-mno-relax", "-Wl,--build-id=none", "-T", HERE / "link.ld",
                "-I", HERE, "-I", isa / "macros" / "scalar", source, "-o", elf)
            rom.unlink(missing_ok=True)
            ram.unlink(missing_ok=True)
            run("riscv64-unknown-elf-objcopy", "-O", "binary", "-j", ".text", elf, rom)
            run("riscv64-unknown-elf-objcopy", "-O", "binary", "-j", ".data", elf, ram)
            cases.append(c_array(f"{name}_code", rom.read_bytes()))
            data = ram.read_bytes()
            args = "MR_NULL, 0"
            if data:
                cases.append(c_array(f"{name}_data", data))
                args = f"{name}_data, sizeof({name}_data)"
            cases.append(f"MR_TEST(xvm_riscv_tests, {name}) {{\n"
                         f"    run_riscv_test(__test_status, {name}_code,\n"
                         f"                   sizeof({name}_code), {args});\n"
                         "}\n")
    generated.write_text("\n".join(cases), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    build(args.checkout.resolve(), args.output.resolve())
