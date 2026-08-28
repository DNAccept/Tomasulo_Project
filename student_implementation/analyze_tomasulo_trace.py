import argparse
import csv
import json
import random
from pathlib import Path

import matplotlib
matplotlib.use("Agg")  # headless-safe: never requires a display
import matplotlib.pyplot as plt

REPO_ROOT = Path(__file__).resolve().parents[1]
TRACES_DIR = REPO_ROOT / "traces"
RESULTS_PROCESSED = REPO_ROOT / "results" / "processed"
RESULTS_FIGURES = REPO_ROOT / "results" / "figures"


# ---------------------------------------------------------------------------
# Loading
# ---------------------------------------------------------------------------

def load_cdb_log(path: Path) -> list[dict]:
    """Load the CDB broadcast log. One row per successful broadcast."""
    with path.open() as f:
        reader = csv.DictReader(f)
        rows = list(reader)
    for row in rows:
        row["cycle"] = int(row["cycle"])
        row["value"] = float(row["value"])
        row["inst_id"] = int(row["inst_id"])
    return rows


def load_rs_occupancy(path: Path) -> list[dict]:
    """
    Load per-cycle reservation-station occupancy records.

    Week 2 update: qj/qk (source-operand producer tags) are now read if
    present in the CSV -- the C/C++ Lead's reservation_station.h struct
    has these fields, and verify_war_waw_trace.py needs them to confirm
    tag-based renaming is working (Sec. L validation requirement).
    qj/qk are optional so this still works against Week 1-style traces
    that don't have them yet.
    """
    with path.open() as f:
        reader = csv.DictReader(f)
        rows = list(reader)
    for row in rows:
        row["cycle"] = int(row["cycle"])
        row["busy"] = row["busy"].strip().lower() in ("1", "true", "yes")
        row["cycles_remaining"] = int(row["cycles_remaining"])
        row["inst_id"] = int(row["inst_id"]) if row["inst_id"] not in ("", "--") else None
        # Optional columns -- normalise "TAG_NONE"/"--"/"" all to None (ready)
        for tag_field in ("qj", "qk"):
            if tag_field in row:
                row[tag_field] = None if row[tag_field] in ("", "--", "TAG_NONE") else row[tag_field]
    return rows


# ---------------------------------------------------------------------------
# Metrics
# ---------------------------------------------------------------------------

def compute_ipc(cdb_log: list[dict], total_instructions: int) -> float:
    """
    IPC = total instructions completed / total cycles elapsed.
    "Cycles elapsed" is taken as the last cycle any instruction wrote its
    result to the CDB, i.e. the cycle the kernel finished executing.
    """
    if not cdb_log:
        raise ValueError("CDB log is empty -- cannot compute IPC.")
    last_write_cycle = max(row["cycle"] for row in cdb_log)
    return round(total_instructions / last_write_cycle, 4)


def compute_rs_occupancy_window(rs_log: list[dict], start_cycle: int, end_cycle: int):
    """
    Return the occupancy rows for cycles [start_cycle, end_cycle] inclusive,
    grouped by cycle, for the "at least one representative window" table
    required by Sec. L of the project brief.
    """
    window = [r for r in rs_log if start_cycle <= r["cycle"] <= end_cycle]
    by_cycle: dict[int, list[dict]] = {}
    for row in window:
        by_cycle.setdefault(row["cycle"], []).append(row)
    return dict(sorted(by_cycle.items()))


# ---------------------------------------------------------------------------
# Plots
# ---------------------------------------------------------------------------

def plot_ipc_comparison(ipc_tomasulo: float, ipc_inorder: float, out_path: Path):
    fig, ax = plt.subplots(figsize=(5, 4))
    labels = ["In-order", "Tomasulo (OoO)"]
    values = [ipc_inorder, ipc_tomasulo]
    ax.bar(labels, values, color=["#888888", "#2b6cb0"])
    ax.set_ylabel("IPC")
    ax.set_title("IPC: Tomasulo vs. In-order Issue")
    for i, v in enumerate(values):
        ax.text(i, v + 0.02, f"{v:.2f}", ha="center")
    fig.tight_layout()
    out_path.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out_path, dpi=150)
    plt.close(fig)


def plot_rs_occupancy_window(rs_log: list[dict], start_cycle: int, end_cycle: int, out_path: Path):
    """Busy/idle timeline per reservation-station tag over the window."""
    window = [r for r in rs_log if start_cycle <= r["cycle"] <= end_cycle]
    tags = sorted({r["rs_tag"] for r in window})
    cycles = sorted({r["cycle"] for r in window})

    fig, ax = plt.subplots(figsize=(8, 0.5 * len(tags) + 2))
    for i, tag in enumerate(tags):
        busy_cycles = [r["cycle"] for r in window if r["rs_tag"] == tag and r["busy"]]
        ax.scatter(busy_cycles, [i] * len(busy_cycles), marker="s", s=80,
                   color="#2b6cb0", label="busy" if i == 0 else None)
    ax.set_yticks(range(len(tags)))
    ax.set_yticklabels(tags)
    ax.set_xticks(cycles)
    ax.set_xlabel("Cycle")
    ax.set_title(f"Reservation-Station Occupancy (cycles {start_cycle}-{end_cycle})")
    if tags:
        ax.legend(loc="upper right")
    fig.tight_layout()
    out_path.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out_path, dpi=150)
    plt.close(fig)


# ---------------------------------------------------------------------------
# Demo mode: synthetic trace so the pipeline is provably working in Week 1
# ---------------------------------------------------------------------------

def make_demo_traces(seed: int = 1):
    """
    Fabricate a small, internally-consistent synthetic trace so every
    function above can be exercised right now, without waiting on the
    C/C++ simulator. This data is NOT real evidence for the report -- it
    only proves the analysis pipeline is wired correctly.
    """
    rng = random.Random(seed)
    tags = ["ADD1", "ADD2", "ADD3", "MUL1", "MUL2", "MUL3"]
    cdb_log = []
    rs_log = []

    inst_id = 1
    cycle_cursor = 1
    for tag in tags:
        latency = 2 if tag.startswith("ADD") else 6
        issue_cycle = cycle_cursor
        for c in range(issue_cycle, issue_cycle + latency):
            rs_log.append({
                "cycle": c, "rs_tag": tag, "busy": True,
                "op": "ADD.D" if tag.startswith("ADD") else "MUL.D",
                "state": "EXEC", "inst_id": inst_id,
                "cycles_remaining": issue_cycle + latency - c,
            })
        write_cycle = issue_cycle + latency
        cdb_log.append({
            "cycle": write_cycle, "tag": tag,
            "value": round(rng.uniform(1, 20), 2),
            "source_rs": tag, "inst_id": inst_id,
        })
        inst_id += 1
        cycle_cursor += 1  # stagger issue cycles

    return cdb_log, rs_log


def write_demo_csvs(cdb_log, rs_log):
    TRACES_DIR.mkdir(parents=True, exist_ok=True)
    cdb_path = TRACES_DIR / "cdb_broadcast_log.demo.csv"
    rs_path = TRACES_DIR / "reservation_station_occupancy.demo.csv"

    with cdb_path.open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=["cycle", "tag", "value", "source_rs", "inst_id"])
        writer.writeheader()
        writer.writerows(cdb_log)

    with rs_path.open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=["cycle", "rs_tag", "busy", "op", "state", "inst_id", "cycles_remaining"])
        writer.writeheader()
        writer.writerows(rs_log)

    return cdb_path, rs_path


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--rs-csv", type=Path, default=TRACES_DIR / "reservation_station_occupancy.csv")
    parser.add_argument("--cdb-csv", type=Path, default=TRACES_DIR / "cdb_broadcast_log.csv")
    parser.add_argument("--total-instructions", type=int, default=None,
                         help="Total instructions in the kernel (from datasets/team_kernel_meta.json if omitted)")
    parser.add_argument("--inorder-ipc", type=float, default=None,
                         help="IPC from the in-order baseline run, for the comparison plot. "
                              "If omitted, auto-loads results/processed/inorder_baseline.json "
                              "(run compute_inorder_baseline.py first).")
    parser.add_argument("--window", type=int, nargs=2, default=(1, 10), metavar=("START", "END"),
                         help="Cycle window to show in the occupancy plot")
    parser.add_argument("--demo", action="store_true",
                         help="Ignore --rs-csv/--cdb-csv; fabricate a synthetic trace to prove the pipeline works")
    args = parser.parse_args()

    if args.demo:
        print("Running in --demo mode: generating a synthetic trace (NOT real simulator output).")
        cdb_log, rs_log = make_demo_traces()
        cdb_path, rs_path = write_demo_csvs(cdb_log, rs_log)
        print(f"  Wrote synthetic {cdb_path.name} and {rs_path.name} to traces/ for inspection.")
        total_instructions = len(cdb_log)
        inorder_ipc = args.inorder_ipc if args.inorder_ipc is not None else 0.55
    else:
        if not args.rs_csv.exists() or not args.cdb_csv.exists():
            print("Real trace files not found yet:")
            print(f"  {args.rs_csv} exists: {args.rs_csv.exists()}")
            print(f"  {args.cdb_csv} exists: {args.cdb_csv.exists()}")
            print()
            print("The C/C++ Lead's simulator hasn't produced these files yet. Run with")
            print("--demo to verify this script's pipeline still works today using synthetic")
            print("data, and rerun for real the moment the simulator's trace output exists --")
            print("no code changes needed here, only the input files.")
            return

        cdb_log = load_cdb_log(args.cdb_csv)
        rs_log = load_rs_occupancy(args.rs_csv)

        total_instructions = args.total_instructions
        if total_instructions is None:
            meta_path = REPO_ROOT / "datasets" / "team_kernel_meta.json"
            if meta_path.exists():
                total_instructions = json.loads(meta_path.read_text())["total_instructions"]
            else:
                raise SystemExit("Pass --total-instructions (couldn't find datasets/team_kernel_meta.json)")

        inorder_ipc = args.inorder_ipc
        if inorder_ipc is None:
            baseline_path = RESULTS_PROCESSED / "inorder_baseline.json"
            if baseline_path.exists():
                inorder_ipc = json.loads(baseline_path.read_text())["ipc_inorder"]
                print(f"Auto-loaded in-order baseline IPC ({inorder_ipc}) from {baseline_path}")
            else:
                raise SystemExit(
                    "No --inorder-ipc given and results/processed/inorder_baseline.json not "
                    "found. Run compute_inorder_baseline.py first, or pass --inorder-ipc <value>."
                )

    ipc_tomasulo = compute_ipc(cdb_log, total_instructions)
    print(f"IPC (Tomasulo, out-of-order): {ipc_tomasulo}")
    print(f"IPC (in-order baseline):      {inorder_ipc}")

    RESULTS_PROCESSED.mkdir(parents=True, exist_ok=True)
    summary_path = RESULTS_PROCESSED / "ipc_summary.json"
    summary_path.write_text(json.dumps({
        "ipc_tomasulo": ipc_tomasulo,
        "ipc_inorder": inorder_ipc,
        "total_instructions": total_instructions,
    }, indent=2))
    print(f"Wrote {summary_path}")

    ipc_fig_path = RESULTS_FIGURES / "ipc_comparison.png"
    plot_ipc_comparison(ipc_tomasulo, inorder_ipc, ipc_fig_path)
    print(f"Wrote {ipc_fig_path}")

    start, end = args.window
    window_data = compute_rs_occupancy_window(rs_log, start, end)
    window_path = RESULTS_PROCESSED / "rs_occupancy_window.json"
    window_path.write_text(json.dumps(window_data, indent=2))
    print(f"Wrote {window_path}")

    occ_fig_path = RESULTS_FIGURES / "rs_occupancy_trace.png"
    plot_rs_occupancy_window(rs_log, start, end, occ_fig_path)
    print(f"Wrote {occ_fig_path}")


if __name__ == "__main__":
    main()
