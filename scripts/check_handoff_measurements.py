"""Validate the published isolated-handoff experiment using only the Python stdlib."""
import csv
from decimal import Decimal
from itertools import product
from pathlib import Path

WORKLOADS = {"constant": 12, "trading": 12, "growing": 32}
MODES = ("direct", "gated", "prepared", "posix")
STAGES = ("record_encode", "append", "journal_sync", "manifest_write",
          "manifest_sync", "rename", "directory_sync")
BASELINE = (1, 4, 5)
CANDIDATE = (2, 3, 6)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read(path, keys):
    records = {}
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            key = tuple(int(row[k]) if k in ("run", "sample") else row[k] for k in keys)
            require(key not in records, f"duplicate observation {key}")
            require(None not in row and None not in row.values(), f"bad row {key}")
            records[key] = row
    return records


def verify(directory):
    raw = read(directory / "handoff-samples.csv", ("run", "workload", "mode", "sample"))
    require(set(raw) == set(product(CANDIDATE, WORKLOADS, MODES, range(1, 31))),
            "incomplete or unexpected sample set")
    summary = read(directory / "handoff-comparison.csv",
                   ("run", "workload", "mode", "storage_stage"))
    categories = [(m, "") for m in MODES] + [("", s) for s in STAGES]
    expected = {(r, w, m, s) for r, w in product(BASELINE + CANDIDATE, WORKLOADS)
                for m, s in categories}
    require(set(summary) == expected, "unexpected run, mode or storage stage")
    for key, row in summary.items():
        run, workload, mode, stage = key
        version = "candidate" if run in CANDIDATE else "baseline"
        require(row["version"] == version and row["samples"] == "30", f"bad run {key}")
        times = [int(row[field]) for field in ("min_ns", "p50_ns", "max_ns")]
        require(0 < times[0] <= times[1] <= times[2], f"invalid distribution {key}")
        if stage:
            continue  # Only aggregate stage timings were published.
        operations = str(WORKLOADS[workload])
        require(row["operations"] == operations, f"operation count {key}")
        if run in BASELINE:
            continue  # Raw export first appeared in the candidate.
        samples = [raw[run, workload, mode, i] for i in range(1, 31)]
        require(all(s["operations"] == operations for s in samples), f"workload {key}")
        elapsed = sorted(int(s["elapsed_ns"]) for s in samples)
        require(times == [elapsed[0], elapsed[15], elapsed[-1]], f"timings {key}")
        for field in ("allocations", "requested_bytes", "journal_bytes"):
            values = [int(s[field]) for s in samples]
            if field == "journal_bytes" and mode != "posix":
                require(not any(values) and not row["mean_journal_bytes"], f"journal {key}")
                continue
            require(min(values) > 0, f"invalid {field} {key}")
            # The probe uses the default six significant digits for means.
            mean = Decimal(format(sum(values) / len(values), ".6g"))
            require(mean == Decimal(row["mean_" + field]), f"{field} mean {key}")

    report = (directory / "handoff.md").read_text(encoding="utf-8").splitlines()
    for workload in WORKLOADS:
        rows = [summary[r, workload, "posix", ""] for r in BASELINE + CANDIDATE]
        cells = [workload.title()]
        for group in (rows[:3], rows[3:]):
            cells.append(", ".join(f"{Decimal(r['p50_ns']) / 1000000:.2f}" for r in group))
        for field in ("mean_allocations", "mean_journal_bytes"):
            values = {int(r[field]) for r in rows}
            require(len(values) == 1, f"{workload} varies across runs for {field}")
            cells.append(f"{values.pop():,}")
        line = "| " + " | ".join(cells) + " |"
        require(report.count(line) == 1, f"expected table row {line}")
    print(f"Verified {len(raw)} samples, {len(summary)} summary rows and 3 report rows")


if __name__ == "__main__":
    verify(Path(__file__).resolve().parents[1] / "docs" / "measurements")
