"""Local CI matrix, environment preflight, scheduling and result summary."""

from __future__ import annotations

import argparse
from concurrent.futures import FIRST_COMPLETED, ThreadPoolExecutor, wait
from dataclasses import dataclass
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile
from threading import Lock
from time import monotonic
from typing import Callable

from ci import toolchain
from ci.display import Activity, preflight_heartbeat, report_activity
from ci.install import cached_env, install, install_python, python_env
from ci.report import LogSummary, diagnostic_text, duration, summarize_log
from ci.workspace import resolve_output_dir


@dataclass(frozen=True)
class Job:
    """One independently runnable verification task."""

    name: str
    profile: str | None
    command: tuple[str, ...]
    windows: bool = False


def matrix() -> list[Job]:
    """Match the full fixed-SDK workflow matrix, once per configuration."""
    run = ("ci/run.py", "--skip-scripts")
    jobs = [Job("scripts", None, ("ci/run.py", "--only-scripts",
                                  "--python-coverage"))]
    for name, target, preset, options in (
        ("win64", "win64", "test", ("--coverage", "--coverage-min-lines", "80")),
        ("win64-host-libc", "win64", "host_libc",
         ("--optimize", "--coverage", "--coverage-min-lines", "83")),
        ("win32", "win32", "win32", ("--optimize",)),
    ):
        jobs.append(Job(name, target, (*run, "--target", target, "--config",
                         f"ci/win/configs/{preset}.config", "--werror",
                         *options), True))
    jobs.append(Job("win64-sanitizers", "sanitize",
                    (*run, "--target", "win64", "--sanitize"), True))
    for target, presets in (
        ("arm-none-eabi", ("test", "minimal", "extra")),
        ("riscv32", ("test",)),
    ):
        for preset in presets:
            name = target + "-" + ("full" if preset == "test" else preset)
            jobs.append(Job(name, target, (*run, "--target", target,
                            "--config", f"ci/baremetal/configs/{preset}.config",
                            "--werror")))
    jobs.extend(Job(chip, "arm-none-eabi",
                    ("ci/platforms/stm32/compile.py", chip))
                for chip in ("f103", "f407", "h563", "h743"))
    jobs.extend(Job(chip, "ch32", ("ci/platforms/compile.py", chip))
                for chip in ("ch32v003", "ch32v203", "ch32v307"))
    jobs.append(Job("zed", "arm-none-eabi", ("ci/platforms/compile.py", "zed")))
    jobs.append(Job("cmake-consumer", "native", ("ci/consumer/run.py",)))
    return jobs


SUITE_FLAGS = {"--all", "--job", "--check", "--list", "--dry-run",
               "--install-missing", "--parallel", "--fail-fast",
               "--upstream-sdk", "--verbose", "--plain"}


def is_suite_command(argv: list[str]) -> bool:
    """Keep existing single-target modifiers and workflow commands compatible."""
    return not argv or any(arg.split("=", 1)[0] in SUITE_FLAGS for arg in argv)


def supported(job: Job) -> bool:
    """Do not execute Windows binaries on an unsupported host."""
    x64 = platform.machine().lower() in ("amd64", "x86_64")
    if job.windows:
        return os.name == "nt" and x64
    if job.profile == "native":
        return (os.name == "nt" or platform.system() == "Linux") and x64
    return True


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Run mrX local CI matrix (single targets: --target NAME)")
    parser.add_argument("--all", action="store_true", help="Run the full matrix")
    parser.add_argument("--job", action="append", choices=[j.name for j in matrix()],
                        help="Select named matrix jobs (repeatable)")
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--list", action="store_true", help="List jobs")
    modes.add_argument("--dry-run", action="store_true", help="Preview commands")
    modes.add_argument("--check", action="store_true", help="Validate tools only")
    parser.add_argument("--install-missing", action="store_true",
                        help="Allow supported package-manager installs")
    parser.add_argument("--parallel", type=int, default=1,
                        help="Concurrent independent jobs (default: 1)")
    parser.add_argument("--jobs", "-j", type=int,
                        help="Compiler workers per build, including platforms and CMake")
    parser.add_argument("--fail-fast", action="store_true",
                        help="Stop scheduling new jobs after a failure")
    parser.add_argument("--plain", action="store_true",
                        help="Compatibility option (text is the default)")
    parser.add_argument("--verbose", action="store_true",
                        help="Print each complete job log after it finishes")
    parser.add_argument("--upstream-sdk", action="store_true",
                        help="Use upstream SDK HEAD for vendor jobs")
    args = parser.parse_args(argv)
    if args.parallel < 1 or (args.jobs is not None and args.jobs < 1):
        parser.error("--parallel and --jobs must be positive")
    if args.install_missing and (args.list or args.dry_run or args.check):
        parser.error("--install-missing requires an actual run")
    if args.all and args.job:
        parser.error("--all cannot be combined with --job")
    return args


def command_for(job: Job, args: argparse.Namespace,
                compiler: str | None = None) -> list[str]:
    command = [sys.executable, "-B", *job.command]
    if compiler:
        command.extend(("--cc", compiler))
    if job.profile:
        workers = args.jobs or min(8, max(1, (os.cpu_count() or 4) // args.parallel))
        command.extend(("--jobs", str(workers)))
    if args.upstream_sdk and job.command[0].startswith("ci/platforms/"):
        command.append("--upstream-sdk")
    return command


class PythonDependenciesMissing(toolchain.ToolchainError):
    """Missing modules that can be installed into the private CI cache."""


def required_modules(job: Job) -> tuple[str, ...]:
    modules = ["kconfiglib", "rich", "prompt_toolkit", "platformdirs"]
    if os.name == "nt":
        modules.append("curses")
    if job.name == "scripts":
        modules.append("coverage")
    if "--coverage" in job.command:
        modules.append("gcovr")
    return tuple(modules)


def prerequisites(modules: tuple[str, ...], env: dict[str, str]) -> None:
    """Check non-compiler dependencies without starting the job."""
    if not shutil.which("git", path=env.get("PATH")):
        raise toolchain.ToolchainError("Git is required")
    check = subprocess.run(
        [sys.executable, "-c", "import " + ", ".join(modules)],
        env=env, capture_output=True, text=True, errors="replace", timeout=30)
    if check.returncode:
        lines = (check.stderr or check.stdout).strip().splitlines()
        reason = lines[-1] if lines else f"exit {check.returncode}"
        raise PythonDependenciesMissing(
            "Python dependencies missing or unusable; use --install-missing "
            "or install scripts/requirements.txt and coverage/gcovr "
            "with ci/constraints.txt: " + reason)


def discover_profile(profile: str, env: dict[str, str]) -> toolchain.Toolchain:
    found = toolchain.discover(profile, base=env)
    if profile == "native" and not shutil.which("cmake", path=found.env["PATH"]):
        raise toolchain.ToolchainError("CMake missing from job PATH")
    return found


def prepare(root: Path, jobs: list[Job], args: argparse.Namespace,
            on_check: Callable[[str], None] | None = None,
            ) -> tuple[dict[str, toolchain.Toolchain | None], dict[str, str],
                       dict[str, str]]:
    """Discover/install once per profile, before any build runs."""
    ready: dict[str, toolchain.Toolchain | None] = {}
    blocked: dict[str, str] = {}
    skipped: dict[str, str] = {}
    env = cached_env(root, dict(os.environ))
    profiles: dict[str, toolchain.Toolchain | str] = {}
    checked: set[tuple[str, ...]] = set()
    for job in jobs:
        if on_check:
            on_check(f"Checking {job.name}")

        def on_install(message: str) -> None:
            if on_check:
                on_check(f"{job.name}: {message}")

        if not supported(job):
            skipped[job.name] = "unsupported host OS/architecture"
            continue
        modules = required_modules(job)
        try:
            if modules not in checked:
                try:
                    prerequisites(modules, env)
                except PythonDependenciesMissing:
                    if not args.install_missing:
                        raise
                    checked.clear()
                    env = install_python(root, env, on_status=on_install)
                    if on_check:
                        on_check(f"Checking {job.name}")
                    prerequisites(modules, env)
                checked.add(modules)
        except (toolchain.ToolchainError, OSError, subprocess.SubprocessError,
                SystemExit) as exc:
            blocked[job.name] = diagnostic_text(str(exc))
            continue

        if job.profile is None:
            ready[job.name] = None
            continue
        profile = job.profile
        try:
            if profile not in profiles:
                try:
                    found = discover_profile(profile, env)
                except toolchain.ToolchainError:
                    override = "MRX_CC_" + profile.upper().replace("-", "_")
                    if not args.install_missing or env.get(override):
                        raise
                    checked.clear()
                    env = install(root, profile, env, on_status=on_install)
                    if on_check:
                        on_check(f"Validating {profile} toolchain")
                    found = discover_profile(profile, env)
                profiles[profile] = found
            found = profiles[profile]
            if isinstance(found, str):
                raise toolchain.ToolchainError(found)
            ready[job.name] = found
        except (toolchain.ToolchainError, OSError, subprocess.SubprocessError,
                SystemExit) as exc:
            reason = diagnostic_text(str(exc))
            if profile not in profiles:
                profiles[profile] = reason
            blocked[job.name] = reason
    return ready, blocked, skipped


def execute(jobs: list[Job], worker: Callable[[Job], int], parallel: int,
            fail_fast: bool, on_tick: Callable[[], None] | None = None
            ) -> dict[str, int | None]:
    """Bound concurrency and stop admitting work on failure, if requested."""
    results: dict[str, int | None] = {}
    pending = iter(jobs)
    stop = False
    with ThreadPoolExecutor(max_workers=parallel) as pool:
        active = {}
        while True:
            while not stop and len(active) < parallel:
                job = next(pending, None)
                if job is None:
                    break
                active[pool.submit(worker, job)] = job
            if not active:
                break
            done, _ = wait(active, timeout=0.5 if on_tick else None,
                           return_when=FIRST_COMPLETED)
            if on_tick:
                on_tick()
            for future in done:
                job = active.pop(future)
                try:
                    code = future.result()
                except Exception as exc:
                    print(f"-- ERROR {job.name}: {diagnostic_text(str(exc))}",
                          file=sys.stderr, flush=True)
                    code = 1
                results[job.name] = code
                if code and fail_fast:
                    stop = True
    for job in pending:
        results[job.name] = None
    return results


def main(root: Path, argv: list[str]) -> int:
    """Keep expected suite-level failures in the same CLI format."""
    try:
        return run_suite(root, argv)
    except SystemExit as exc:
        if not isinstance(exc.code, str):
            raise
        reason = diagnostic_text(exc.code).removeprefix("ERROR: ")
        print(f"-- ERROR: {reason}", file=sys.stderr, flush=True)
        return 1
    except (OSError, toolchain.ToolchainError, subprocess.SubprocessError) as exc:
        reason = diagnostic_text(str(exc)).removeprefix("ERROR: ")
        print(f"-- ERROR: {reason}", file=sys.stderr, flush=True)
        return 1


def run_suite(root: Path, argv: list[str]) -> int:
    args = parse_args(argv)
    jobs = [job for job in matrix() if not args.job or job.name in args.job]
    if args.list or args.dry_run:
        for job in jobs:
            print(f"{job.name:24} {'supported' if supported(job) else 'unsupported'}"
                  + ("  " + subprocess.list2cmdline(command_for(job, args))
                     if args.dry_run else ""))
        return 0

    start = monotonic()
    print(f"-- Checking CI environment ({len(jobs)} jobs)", flush=True)
    checking = "Checking dependencies"

    def on_check(name: str) -> None:
        nonlocal checking
        checking = name

    with preflight_heartbeat(lambda: checking):
        ready, blocked, skipped = prepare(root, jobs, args, on_check)
    print(f"-- Ready: {len(ready)}, Blocked: {len(blocked)}, "
          f"Skipped: {len(skipped)}", flush=True)
    # Group identical toolchains and failures rather than printing a long
    # absolute path or error for every matrix entry.
    compilers: dict[str, list[str]] = {}
    for name, tc in ready.items():
        compiler = tc.compiler if tc else sys.executable
        compilers.setdefault(compiler, []).append(name)
    if args.check or args.verbose:
        for compiler, names in compilers.items():
            print(f"-- Found compiler: {compiler}")
            print(f"   Jobs: {', '.join(names)}")
    for status, unavailable in (("BLOCKED", blocked), ("SKIP", skipped)):
        reasons: dict[str, list[str]] = {}
        for name, reason in unavailable.items():
            reasons.setdefault(reason, []).append(name)
        for reason, names in reasons.items():
            print(f"-- {status} {', '.join(names)}")
            print("   " + reason.replace("\n", "\n   "), flush=True)
    if args.check:
        return int(bool(blocked) or not ready)

    base = resolve_output_dir(root, root / "build/ci/suites")
    base.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="suite-", dir=base))
    runnable = [job for job in jobs if job.name in ready]
    print(f"-- Running {len(runnable)} jobs (parallel: {args.parallel})")
    print(f"-- Logs: {output}", flush=True)

    lock = Lock()
    completed = 0
    times: dict[str, float] = {}
    details: dict[str, str] = {}
    excerpts: dict[str, tuple[str, ...]] = {}
    active: dict[str, Activity] = {}

    def refresh() -> None:
        with lock:
            report_activity(active)

    def worker(job: Job) -> int:
        nonlocal completed
        tc = ready[job.name]
        command = command_for(job, args, tc.compiler if tc else None)
        log = output / f"{job.name}.log"
        began = monotonic()
        with lock:
            active[job.name] = Activity(log, began)
            print(f"-- Running {job.name}", flush=True)
        try:
            with log.open("wb") as stream:
                env = python_env(root, tc.env if tc else dict(os.environ))
                env["PYTHONUNBUFFERED"] = "1"
                env["MRX_CI_PROGRESS"] = "1"
                result = subprocess.run(
                    command, cwd=root, env=env, stdout=stream,
                    stderr=subprocess.STDOUT)
            code = result.returncode
        except (OSError, subprocess.SubprocessError) as exc:
            code = 1
            try:
                with log.open("ab") as stream:
                    stream.write(f"\n[ci] ERROR: {exc}\n".encode("utf-8"))
            except OSError:
                # A log destination failure must still finish the job.
                summary = LogSummary(excerpt=(f"Cannot write {log.name}: {exc}",))
            else:
                summary = None
        else:
            summary = None
        if summary is None:
            try:
                summary = summarize_log(log, failed=code != 0)
            except OSError as exc:
                code = 1
                summary = LogSummary(excerpt=(f"Cannot read {log.name}: {exc}",))
        elapsed = monotonic() - began
        state = "PASS" if code == 0 else "FAIL"
        with lock:
            completed += 1
            active.pop(job.name, None)
            times[job.name] = elapsed
            details[job.name] = summary.detail
            if code:
                reason = f"exit {toolchain.exit_description(code)}"
                details[job.name] = ", ".join(
                    filter(None, (reason, summary.detail)))
                excerpts[job.name] = summary.excerpt
            print(f"[{completed}/{len(runnable)}] {state} {job.name} "
                  f"({duration(elapsed)})"
                  + (f" - {details[job.name]}" if details[job.name] else ""),
                  flush=True)
            if args.verbose and log.is_file():
                try:
                    raw = log.read_text(encoding="utf-8", errors="replace")
                except OSError as exc:
                    print(f"-- Cannot read {log.name}: {exc}", flush=True)
                else:
                    print(f"\n-- Log: {log.name}")
                    print(raw, end="")
                    print(f"\n-- End log: {log.name}\n", flush=True)
            elif code:
                if log.is_file():
                    print(f"   See {log.name}")
                for line in summary.excerpt:
                    print(f"   {diagnostic_text(line)}")
                print(flush=True)
        return code

    results = ({job.name: None for job in runnable}
               if blocked and args.fail_fast else
               execute(runnable, worker, args.parallel, args.fail_fast,
                       on_tick=refresh))
    states: dict[str, str] = {}
    rows = ["=== CI summary ===", "",
            f"{'Job':24} {'Result':9} {'Time':>9}  Details",
            "-" * 72]
    for job in jobs:
        name = job.name
        state = ("BLOCKED" if name in blocked else "SKIP" if name in skipped
                 else "NOT RUN" if results[name] is None
                 else "PASS" if results[name] == 0 else "FAIL")
        states[name] = state
        elapsed = duration(times[name]) if name in times else "-"
        detail = details.get(name, "")
        if state == "FAIL":
            detail += f" | {name}.log" if detail else f"{name}.log"
        rows.append(f"{name:24} {state:9} {elapsed:>9}  {detail}".rstrip())
    counts = "  ".join(f"{state}: {list(states.values()).count(state)}"
                       for state in ("PASS", "FAIL", "BLOCKED", "SKIP", "NOT RUN"))
    total_time = duration(monotonic() - start)
    rows.extend(("", counts, f"Total time: {total_time}", f"Logs: {output}"))
    for name, reason in blocked.items():
        rows.extend(("", f"BLOCKED {name}: {reason}"))
    for name, reason in skipped.items():
        rows.append(f"SKIP {name}: {reason}")
    for name in states:
        if name in excerpts:
            rows.extend(("", f"FAIL {name} ({name}.log):",
                         *(f"  {line}" for line in excerpts[name])))
    report = output / "summary.txt"
    report.write_text("\n".join(rows) + "\n", encoding="utf-8")
    # Job results have already been printed; keep the terminal summary short.
    for name, state in states.items():
        if state == "NOT RUN":
            print(f"-- NOT RUN {name}")
    print(f"-- CI summary: {counts}")
    print(f"-- Total time: {total_time}")
    print(f"-- Summary: {report.name}", flush=True)
    return int(bool(blocked) or not runnable
               or any(code != 0 for code in results.values()))
