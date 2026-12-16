"""Shared build concurrency options and vendor object compilation."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess


def add_jobs_argument(parser: argparse.ArgumentParser) -> None:
    def positive(value: str) -> int:
        jobs = int(value)
        if jobs < 1:
            raise argparse.ArgumentTypeError("must be positive")
        return jobs

    parser.add_argument("--jobs", "-j", type=positive, help="Parallel compiler workers")


def compile_objects(root: Path, work: Path, cc: str, flags: list[str | Path],
                    sources: list[Path], label: str, jobs: int | None) -> bool:
    """Compile repository-relative paths and report diagnostics in source order."""
    def compile_one(source: Path) -> subprocess.CompletedProcess:
        obj = (work / source).with_suffix(".o")
        obj.parent.mkdir(parents=True, exist_ok=True)
        command = [cc, *flags, "-c", source, "-o", obj]
        try:
            return subprocess.run(command, cwd=root, capture_output=True,
                                  text=True, errors="replace", timeout=180)
        except subprocess.TimeoutExpired as exc:
            return subprocess.CompletedProcess(
                command, 1, "", f"Compilation timed out after {exc.timeout}s\n")

    if os.environ.get("MRX_CI_PROGRESS"):
        print(f"[ci] Progress: Compiling {len(sources)} platform objects", flush=True)
    passed = 0
    with ThreadPoolExecutor(max_workers=jobs or min(8, os.cpu_count() or 1)) as pool:
        for source, result in zip(sources, pool.map(compile_one, sources)):
            print(f"{'FAIL' if result.returncode else 'PASS'} {source}")
            print(result.stdout + result.stderr, end="")
            passed += result.returncode == 0
    print(f"{passed}/{len(sources)} {label} platform objects compiled")
    return passed == len(sources)
