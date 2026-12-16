"""Compact CI reporting; preserve original per-job logs on disk."""

from collections import deque
from dataclasses import dataclass
from pathlib import Path
import re


ANSI = re.compile(r"\x1b\[[0-?]*[ -/]*[@-~]")
ERROR = re.compile(
    r"(?i)(?:\bfatal(?: error)?:|\berror:|\bruntime error:|"
    r"\bundefined reference\b|\bERROR\[|\bFAILED\b|"
    r"^FAIL(?:\s|:)|^ERROR:|\bexception:|\b\w+(?:Error|Exception):|"
    r"\b0xC000[0-9A-F]{4}\b)"
)
ZERO_FAILED = re.compile(r"\[\s*FAILED\s*\]\s*0\s+tests")


def diagnostic_text(message: str) -> str:
    """Remove internal runner prefixes only at the public CLI boundary."""
    return re.sub(r"^\[(?:ci|consumer-ci)\]\s*", "", message,
                  flags=re.MULTILINE)


@dataclass(frozen=True)
class LogSummary:
    """Derived display details, not the authoritative test status."""

    detail: str = ""
    excerpt: tuple[str, ...] = ()


def summarize_log(path: Path, failed: bool = False) -> LogSummary:
    """Extract metrics and bounded failure context without rewriting a log."""
    tests = ""
    coverage = ""
    compiled = ""
    cache_hits = 0
    cache_misses = 0
    sdk_error = ""
    errors: deque[str] = deque(maxlen=12)
    tail: deque[str] = deque(maxlen=8)
    with path.open(encoding="utf-8", errors="replace") as stream:
        for raw in stream:
            line = ANSI.sub("", raw).strip()
            if not line:
                continue
            match = re.fullmatch(r"Ran (\d+) tests? in .+", line)
            if match:
                tests = f"{match[1]} Python tests"
            match = re.fullmatch(r"\[\s*PASSED\s*\]\s*(\d+) tests?", line)
            if match:
                tests = f"{match[1]} C tests passed"
            match = re.fullmatch(r"TOTAL\s+\d+\s+\d+\s+(\d+%)", line)
            if match:
                coverage = f"coverage {match[1]}"
            match = re.match(r"^lines:\s*([\d.]+%)", line)
            if match:
                coverage = f"coverage {match[1]}"
            match = re.fullmatch(r"(\d+/\d+) .+ platform objects compiled", line)
            if match:
                compiled = f"{match[1]} objects compiled"
            if line.startswith("[consumer] startup ok:"):
                compiled = "startup verified"
            if path.stem != "scripts":
                if line.startswith("[ci] Progress: Using cached SDK "):
                    cache_hits += 1
                elif line.startswith("[ci] Progress: SDK cache miss: "):
                    cache_misses += 1
                elif line.startswith("[ci] ERROR:") and " SDK: " in line:
                    sdk_error = line
            if failed:
                if not (line.startswith(("Delete:", "Copy:", "Build:"))
                        or "platform uninstall" in line):
                    tail.append(line)
                if ERROR.search(line) and not ZERO_FAILED.search(line):
                    errors.append(line)
    sdk = (f"SDK cache {cache_hits}/{cache_hits + cache_misses} hits"
           if cache_hits or cache_misses else "")
    details = ", ".join(filter(None, (tests, coverage, compiled, sdk)))
    if not failed:
        return LogSummary(details)
    if sdk_error:
        return LogSummary(details, (sdk_error,))
    # Include diagnostic lines even when cleanup follows the actual failure.
    # Prefer actual diagnostics over traceback frames and cleanup noise.
    excerpt = tuple(dict.fromkeys(errors or tail))
    return LogSummary(details, excerpt)


def duration(seconds: float) -> str:
    """Format durations without excessive decimal precision."""
    if seconds < 60:
        return f"{seconds:.1f}s"
    minutes, seconds = divmod(int(seconds), 60)
    return f"{minutes}m {seconds:02d}s"
