"""Simple, append-only progress messages for local CI."""

from __future__ import annotations

from contextlib import contextmanager
from dataclasses import dataclass
from pathlib import Path
import re
from threading import Event, Thread
from time import monotonic
from typing import Callable, Iterator

from ci.report import ANSI, duration


HEARTBEAT = 10.0


@dataclass
class Activity:
    """Observed log activity, not an estimate of job completion."""

    log: Path
    started: float
    size: int = 0
    last_write: float | None = None
    phase: str = "Preparing workspace"
    pending: bytes = b""
    last_report: float | None = None
    reported_phase: str = "Preparing workspace"

    def sample(self, now: float) -> None:
        """Read only new log bytes (bounded to the most recent 64 KiB)."""
        try:
            size = self.log.stat().st_size
            if size == self.size:
                return
            offset = max(0, size - 65536,
                         self.size if size >= self.size else 0)
            with self.log.open("rb") as stream:
                stream.seek(offset)
                data = stream.read(size - offset)
        except OSError:
            return
        if offset != self.size or size < self.size:
            self.pending = b""
        self.size = size
        self.last_write = now
        lines = (self.pending + data).split(b"\n")
        self.pending = lines.pop()[-65536:]
        for raw in lines:
            line = ANSI.sub("", raw.decode("utf-8", errors="replace")).strip()
            phase = log_phase(line)
            if self.log.stem == "scripts" and phase not in (
                    "Python tests", "Python coverage"):
                continue
            if phase:
                self.phase = phase

    def describe(self, now: float) -> str:
        since = now - (self.last_write if self.last_write is not None
                       else self.started)
        if self.last_write is None:
            return f"no output yet ({duration(since)})"
        return f"last log {duration(since)} ago"


def log_phase(line: str) -> str | None:
    """Recognize actual stage messages without showing noisy commands."""
    if line.startswith("[ci] Progress: "):
        return line.removeprefix("[ci] Progress: ")
    if line.startswith("==="):
        if "Host CLI" in line:
            return "Python tests"
        if "Prepare target" in line:
            return "Generating configuration"
        if "Compile & link" in line:
            return "Compile & link"
        if "Run full mrX C test" in line:
            return "C tests"
        if "Cross-compile output" in line:
            return "Checking ELF"
    if line.startswith("[ci] Workspace:"):
        return "Preparing workspace"
    if line.startswith("[ci] Compiler:"):
        return "Compiler validated"
    if line.startswith("[ci] $ "):
        if " -m coverage xml " in line or " -m coverage report " in line:
            return "Python coverage"
        if "gcovr" in line:
            return "C coverage"
        if " platform uninstall " in line:
            return "Cleaning workspace"
        if " platform install " in line:
            return "Installing platform"
        if "link.rsp" in line:
            return "Linking"
    for prefix, action in (("Fetching SDK: ", "Fetching"),
                           ("Checking out SDK: ", "Checking out")):
        if line.startswith(prefix):
            url = line.removeprefix(prefix).split()[0]
            repo = url.rstrip("/").rsplit("/", 1)[-1].removesuffix(".git")
            return f"{action} {repo}"
    if line.startswith("STM32"):
        return "Preparing vendor SDK"
    match = re.match(r"\[ci\] Compiling (\d+) translation units", line)
    if match:
        return f"Compiling 0/{match[1]}"
    match = re.match(r"\[(\d+)/(\d+)\] ", line)
    if match:
        return f"CMake build {match[1]}/{match[2]}"
    if line.startswith("[consumer-ci] $ "):
        if line.endswith(" --target consumer_startup"):
            return "Startup verification"
        if "cmake --build " in line:
            return "CMake build"
        if "cmake -S " in line:
            return "CMake configure"
        return "Generating configuration"
    return None


@contextmanager
def preflight_heartbeat(label: Callable[[], str],
                        interval: float = HEARTBEAT) -> Iterator[None]:
    """Keep reporting while discovery or provisioning is blocked on a call."""
    stop = Event()
    began = monotonic()

    def pulse() -> None:
        while not stop.wait(interval):
            print(f"-- {label()} (still running, {duration(monotonic() - began)})",
                  flush=True)

    thread = Thread(target=pulse, name="ci-preflight-heartbeat", daemon=True)
    thread.start()
    try:
        yield
    finally:
        stop.set()
        thread.join()


def phase_group(phase: str) -> str:
    """Treat changing compile counters as progress within one phase."""
    if phase.startswith("Compiling "):
        return "Compiling"
    if phase.startswith("CMake build"):
        return "CMake build"
    return phase


def report_activity(running: dict[str, Activity], *,
                    now: float | None = None) -> None:
    """Report stage changes promptly; throttle progress and waiting messages."""
    now = monotonic() if now is None else now
    for name, activity in running.items():
        activity.sample(now)
        previous = (activity.started if activity.last_report is None
                    else activity.last_report)
        changed = phase_group(activity.phase) != phase_group(
            activity.reported_phase)
        if not changed and now - previous < HEARTBEAT:
            continue
        elapsed = duration(now - activity.started)
        if changed or activity.phase != activity.reported_phase:
            detail = elapsed
        else:
            detail = f"still running, {elapsed}, {activity.describe(now)}"
        print(f"-- {name}: {activity.phase} ({detail})", flush=True)
        activity.last_report = now
        activity.reported_phase = activity.phase
