"""Build the Win64 timing and profiling passes in a disposable snapshot."""

from dataclasses import replace
from pathlib import Path
import os
import shutil
import sys

from ci.run import (ROOT, TARGETS, compile_sources, export_default_ld_script,
                    link_binary, run_cmd)


def main(output: Path, cc: str, ld: str, jobs: int, suites: list[str]) -> None:
    target = TARGETS["win64"]
    bench = ROOT / "benchmark"
    host = bench / "win64"
    include = output / "include"
    obj = output / "obj"
    obj.mkdir()
    env = dict(os.environ)
    run_cmd([sys.executable, "scripts", "platform", "install", "-i", target.platform_toml])
    config = output / ".config"
    shutil.copyfile(host / "win64.config", config)
    run_cmd([sys.executable, "scripts", "kconfig", "--no-ui", "-k", "Kconfig",
             "-c", str(config), "-o", str(include / "mrX/mr_config.h")])
    run_cmd([sys.executable, "scripts", "htc", "-i", str(host / "board.hts"),
             "-o", str(include / "mrX/mr_hardgen.h"), "--no-cpp"])
    script = output / "win64.lds"
    export_default_ld_script(ld, script, env)
    run_cmd([sys.executable, "scripts", "sections", "-i", str(script)])

    sources = [bench / "benchmark.c", host / "main.c"]
    for folder in ("kernel", "libc", "fs", "drivers", "platform"):
        sources.extend(sorted((ROOT / folder).rglob("*.c")))
    for folder in ("kernel", "libc", "fs"):
        sources.extend(sorted((bench / folder).rglob("*.c")))
    includes = [include, ROOT / "include", bench]
    flags = [*target.cflags, "-O2", "-Werror"]
    objects = compile_sources(cc, sources, obj, includes, flags, jobs, env)
    if not objects:
        raise SystemExit("Compilation failed")
    exe = output / "benchmark.exe"
    link_binary(cc, objects, script, exe, target, False, False, output, env)
    run_cmd([str(exe), *suites], env=env, cwd=output)

    # Keep the heap snapshot overhead out of both latency and IRQ measurements.
    for name, wrap in (("irq", "-Wl,--wrap=mr_port_irq_disable,--wrap=mr_port_irq_enable"),
                       ("heap", "-Wl,--wrap=mr_port_irq_enable")):
        probe = host / f"{name}_probe.c"
        probes = compile_sources(cc, [probe], obj, includes, flags, jobs, env)
        if not probes:
            raise SystemExit(f"{name} probe compilation failed")
        profile = replace(target, ldflags=(*target.ldflags, wrap))
        exe = output / f"benchmark_{name}.exe"
        link_binary(cc, objects + probes, script, exe, profile, False, False, output, env)
        run_cmd([str(exe), *suites], env=env, cwd=output)


if __name__ == "__main__":
    main(Path(sys.argv[1]), sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5:])
