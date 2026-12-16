"""Reduce raw reference ticks to per-operation timings and compare baselines."""

import csv
from math import ceil
from pathlib import Path
from statistics import fmean


def samples(path: Path) -> tuple[dict, dict]:
    gauges = {}
    groups = {}
    with path.open(encoding="ascii", newline="") as stream:
        for name, raw, operations, payload in csv.reader(stream):
            ticks, count, size = int(raw), int(operations), int(payload)
            if min(ticks, count, size) < 0:
                raise ValueError(f"Invalid measurement: {name}")
            if not count:
                gauges[name] = ticks
                continue
            groups.setdefault((name, count, size), []).append(ticks)
    if gauges.get("tsc_hz", 0) <= 0 or "overhead_ticks" not in gauges:
        raise ValueError("Missing clock calibration")
    metrics = {}
    for (name, count, size), ticks in groups.items():
        if name in metrics or len(ticks) != gauges.get("samples"):
            raise ValueError(f"Inconsistent sample group: {name}")
        scale = 1e9 / gauges["tsc_hz"] / count
        values = sorted(max(0, t - gauges["overhead_ticks"]) * scale for t in ticks)
        mean = fmean(values)
        row = {"samples": len(values), "operations": count, "bytes": size,
               "min": values[0], "avg": mean, "max": values[-1]}
        for p in (50, 95, 99):
            row[f"p{p}"] = values[ceil(len(values) * p / 100) - 1]
        if size and mean:
            row["MB/s"] = size * 1000 / mean
        metrics[name] = row
    return gauges, metrics


def summary(result: dict, baseline: dict | None = None) -> str:
    if baseline is not None:
        if baseline.get("schema") != result["schema"] or baseline.get("builds") != result["builds"]:
            raise ValueError("Baseline build, configuration or schema mismatch")
        if result["metrics"]:
            if baseline.get("cpu") != result["cpu"]:
                raise ValueError("Baseline CPU mismatch")
            if baseline.get("suite") != result["suite"]:
                raise ValueError("Baseline suite mismatch")
            if baseline.get("metrics", {}).keys() != result["metrics"].keys():
                raise ValueError("Baseline metrics mismatch")
            for name, row in result["metrics"].items():
                if any(row[key] != baseline["metrics"][name].get(key)
                       for key in ("operations", "bytes", "samples")):
                    raise ValueError(f"Baseline workload mismatch: {name}")
    old = baseline or {}
    lines = []
    if result["metrics"]:
        lines.append(f"{'Win64 ns/op':28} {'min':>9} {'avg':>9} {'p50':>9} "
                     f"{'p95':>9} {'p99':>9} {'max':>11} {'MB/s':>9}  p50 delta")
        for name, row in sorted(result["metrics"].items()):
            prev = old.get("metrics", {}).get(name, {}).get("p50")
            delta = f"{row['p50'] / prev - 1:+.1%}" if prev else "-"
            rate = f"{row['MB/s']:.1f}" if "MB/s" in row else "-"
            lines.append(f"{name:28} {row['min']:9.2f} {row['avg']:9.2f} "
                         f"{row['p50']:9.2f} {row['p95']:9.2f} {row['p99']:9.2f} "
                         f"{row['max']:11.2f} {rate:>9}  {delta}")
        for key, value in result["gauges"].items():
            prev = old.get("gauges", {}).get(key)
            delta = f" ({value - prev:+d})" if key.startswith("heap.") and prev is not None else ""
            lines.append(f"{key}: {value}{delta}")
    for target, row in result["sizes"].items():
        fields = []
        for key, value in row.items():
            prev = old.get("sizes", {}).get(target, {}).get(key)
            delta = f" ({value - prev:+d})" if prev is not None else ""
            fields.append(f"{key}: {value}{delta}")
        lines.append(f"{target:28} " + "   ".join(fields))
    return "\n".join(lines) + "\n"
