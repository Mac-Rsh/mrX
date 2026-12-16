"""Run Win64 benchmarks or measure ARM / RV32 firmware size."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
if __name__ == "__main__":
    sys.path.insert(0, str(ROOT))

from ci import toolchain
from benchmark.report import samples, summary
from benchmark.size import footprint
from ci.build import add_jobs_argument
from ci.install import cached_env
from ci.run import TARGETS
from ci.workspace import isolated_workspace, resolve_output_dir


def build(output: Path, name: str, target: str, jobs: int, options: list[str]) -> dict:
    print(f"-- Building {name}", flush=True)
    tc = toolchain.discover(target, base=cached_env(ROOT, dict(os.environ)), pthread=False)
    version = subprocess.check_output([tc.compiler, "--version"], env=tc.env,
                                      text=True, timeout=15).splitlines()[0]
    directory = output / name
    log = output / f"{name}.log"
    with log.open("wb") as stream:
        if target == "win64":
            directory.mkdir()
            with isolated_workspace(ROOT, parent=directory) as workspace:
                cmd = [sys.executable, "-B", "-m", "benchmark.win64.build",
                       str(directory), tc.compiler, tc.linker, str(jobs), *options]
                proc = subprocess.run(cmd, cwd=workspace, env=tc.env,
                                      stdout=stream, stderr=subprocess.STDOUT)
        else:
            cmd = [sys.executable, "-B", "ci/run.py", "--target", target, "--skip-scripts",
                   "--cc", tc.compiler, "--werror", "-j", str(jobs), "--build-dir",
                   str(directory), *options]
            proc = subprocess.run(cmd, cwd=ROOT, stdout=stream, stderr=subprocess.STDOUT)
    if proc.returncode:
        raise SystemExit(f"{name} failed; see {log}")
    if target != "win64":
        nm = subprocess.check_output([tc.compiler, "-print-prog-name=nm"],
                                     env=tc.env, text=True, timeout=15).strip()
        with (directory / "symbols.txt").open("wb") as stream:
            subprocess.run([nm, "-S", "--defined-only", str(directory / TARGETS[target].output_name)],
                           env=tc.env, stdout=stream, check=True, timeout=30)
    config = (output / name / ".config").read_bytes()
    return {"compiler": version, "machine": tc.machine,
            "optimization": "-O2" if target == "win64" else "-Os",
            "config_sha256": hashlib.sha256(config).hexdigest()}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    add_jobs_argument(parser)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--size", action="store_true", help="Measure bare-metal images only")
    mode.add_argument("--suite", help="Run one Win64 benchmark suite")
    parser.add_argument("--target", choices=("arm-none-eabi", "riscv32"),
                        help="Limit --size to one target")
    parser.add_argument("--compare", type=Path, help="Previous results.json")
    args = parser.parse_args()
    if args.target and not args.size:
        parser.error("--target requires --size")
    jobs = args.jobs or min(8, os.cpu_count() or 1)
    baseline = json.loads(args.compare.read_text(encoding="utf-8")) if args.compare else None
    base = resolve_output_dir(ROOT, ROOT / "build/benchmark")
    base.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="run-", dir=base))
    print(f"-- Results: {output}", flush=True)
    result = {"schema": 1, "cpu": platform.processor(), "host": platform.platform(),
              "revision": subprocess.check_output(["git", "rev-parse", "HEAD"],
                                                  cwd=ROOT, text=True).strip(),
              "dirty": bool(subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT)),
              "builds": {}, "metrics": {}, "sizes": {}, "gauges": {}}
    if args.size:
        for preset in ("minimal", "test"):
            label = "minimal" if preset == "minimal" else "full"
            source = ROOT / f"ci/baremetal/configs/{preset}.config"
            config = output / f"{label}.config"
            config.write_text(source.read_text(encoding="utf-8").replace(
                "CONFIG_MR_USE_TEST=y", "# CONFIG_MR_USE_TEST is not set"), encoding="utf-8")
            for target in ([args.target] if args.target else ["arm-none-eabi", "riscv32"]):
                name = f"{target}-{label}"
                result["builds"][name] = build(output, name, target, jobs, ["--config", str(config)])
                symbols = (output / name / "symbols.txt").read_text(encoding="utf-8")
                result["sizes"][name] = footprint(output / name / TARGETS[target].output_name,
                                                  symbols)
    else:
        options = [args.suite] if args.suite else []
        result["builds"]["win64"] = build(output, "win64", "win64", jobs, options)
        gauges, metrics = samples(output / "win64/samples.csv")
        expected = {args.suite} if args.suite else {
            "object", "fifo", "irq", "slab", "timer", "work", "malloc", "vfs"}
        missing = expected - {name.partition(".")[0] for name in metrics}
        if missing:
            raise ValueError(f"Missing benchmark samples: {sorted(missing)}")
        irq, _ = samples(output / "win64/irq.csv")
        gauges["irq.max_masked_ns"] = round(
            max(0, irq["irq.max_masked_ticks"] - irq["overhead_ticks"]) * 1e9 / irq["tsc_hz"], 2)
        heap, _ = samples(output / "win64/heap.csv")
        peak = heap["heap.peak_bytes"]
        if not heap["heap.used_after_init_bytes"] <= peak <= heap["heap.reserved_bytes"]:
            raise ValueError("Inconsistent heap usage")
        if "malloc.alloc.128" in metrics and peak < 64 * 56:
            raise ValueError("Heap probe missed the 64-block malloc workload")
        gauges.update((key, value) for key, value in heap.items() if key.startswith("heap."))
        result.update(gauges=gauges, metrics=metrics, unit="ns/op", suite=args.suite)
    (output / "results.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    text = summary(result, baseline)
    (output / "summary.txt").write_text(text, encoding="utf-8")
    print(text, end="")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, toolchain.ToolchainError, subprocess.SubprocessError) as exc:
        raise SystemExit(f"Benchmark failed: {exc}") from None
