import argparse
import csv
import json
import re
import sys
from pathlib import Path

import matplotlib
matplotlib.use("Agg")  # headless-safe for CI / no-display environments
import matplotlib.pyplot as plt

# ---------------------------------------------------------------------------
# Trace log parsing
# ---------------------------------------------------------------------------

CYCLE_HEADER_RE = re.compile(r"CYCLE\s+(\d+)")
DONE_RE = re.compile(r"SIMULATION COMPLETED AT CYCLE\s+(\d+)")
RS_ROW_RE = re.compile(
    r"^(?P<tag>\w+)\s*\|\s*(?P<busy>YES|NO)\s*\|\s*(?P<op>[\w. -]+?)\s*\|"
)
CDB_BROADCAST_RE = re.compile(
    r"BROADCAST\s*->\s*Producer:\s*(?P<tag>\w+),\s*Value:\s*(?P<value>[-\d.]+)\s*\(Inst #(?P<inst>\d+)\)"
)
SUMMARY_ROW_RE = re.compile(
    r"^(?P<id>\d+)\s*\|\s*(?P<instr>.+?)\s*\|\s*(?P<issue>--|\d+)\s*\|"
    r"\s*(?P<exec>--|\d+\s*\.\.\s*\d+)\s*\|\s*(?P<write>--|\d+)\s*$"
)
FINAL_REG_RE = re.compile(r"^(F\d+)\s*=\s*([-\d.]+)")


def parse_trace(trace_path: Path):
    """Parse the trace log into structured events.

    Returns a dict with:
      occupancy: list of (cycle, tag, busy: bool, op: str)
      cdb_events: list of (cycle, tag, value, inst_id)
      total_cycles: int
      instructions: list of {id, text, issue, exec_start, exec_end, write}
      final_registers: dict reg -> float
    """
    text = trace_path.read_text()
    lines = text.splitlines()

    occupancy = []
    cdb_events = []
    total_cycles = None
    current_cycle = None
    in_final_summary = False
    in_final_regs = False
    instructions = []
    final_registers = {}

    for line in lines:
        m = CYCLE_HEADER_RE.search(line)
        if m and "COMPLETED" not in line:
            current_cycle = int(m.group(1))
            continue

        m = DONE_RE.search(line)
        if m:
            total_cycles = int(m.group(1))
            continue

        if "Final Instruction Summary Table" in line:
            in_final_summary = True
            in_final_regs = False
            continue
        if "Final Register File Values" in line:
            in_final_summary = False
            in_final_regs = True
            continue

        if in_final_summary:
            row = SUMMARY_ROW_RE.match(line.strip())
            if row:
                instructions.append({
                    "id": int(row.group("id")),
                    "text": row.group("instr").strip(),
                    "issue": row.group("issue"),
                    "exec": row.group("exec").replace(" ", ""),
                    "write": row.group("write"),
                })
            continue

        if in_final_regs:
            m = FINAL_REG_RE.match(line.strip())
            if m:
                final_registers[m.group(1)] = float(m.group(2))
            continue

        if current_cycle is not None:
            rs = RS_ROW_RE.match(line.strip())
            if rs:
                occupancy.append((
                    current_cycle, rs.group("tag"),
                    rs.group("busy") == "YES", rs.group("op").strip(),
                ))
                continue
            cdb = CDB_BROADCAST_RE.search(line)
            if cdb:
                cdb_events.append((
                    current_cycle, cdb.group("tag"),
                    float(cdb.group("value")), int(cdb.group("inst")),
                ))

    if total_cycles is None and occupancy:
        total_cycles = max(c for c, *_ in occupancy)

    return {
        "occupancy": occupancy,
        "cdb_events": cdb_events,
        "total_cycles": total_cycles,
        "instructions": instructions,
        "final_registers": final_registers,
    }


# ---------------------------------------------------------------------------
# Metrics
# ---------------------------------------------------------------------------

def compute_ipc(parsed: dict) -> dict:
    n_instr = len(parsed["instructions"])
    cycles = parsed["total_cycles"] or 1
    ipc = n_instr / cycles

    tags = sorted({tag for _, tag, _, _ in parsed["occupancy"]})
    busy_cycles = {tag: 0 for tag in tags}
    for _, tag, busy, _ in parsed["occupancy"]:
        if busy:
            busy_cycles[tag] += 1
    occupancy_pct = {
        tag: round(100.0 * busy_cycles[tag] / cycles, 1) for tag in tags
    }

    return {
        "num_instructions": n_instr,
        "total_cycles": cycles,
        "ipc": round(ipc, 4),
        "reservation_station_occupancy_pct": occupancy_pct,
        "cdb_broadcasts": len(parsed["cdb_events"]),
    }


def verify_against_kernel(parsed: dict, kernel_path: Path) -> dict:
    """Cross-check the simulator's final register values against the
    reference values gen_tomasulo_kernel.py computed in-order.

    This is the automated half of the Project 5 §G validation gate: the
    Testing/Validation Lead still owns the *manual* WAR/WAW hand trace,
    but this gives an automated full-kernel numerical check to run every
    time the simulator changes.
    """
    kernel = json.loads(kernel_path.read_text())
    expected = kernel["expected_final_registers"]
    actual = parsed["final_registers"]

    mismatches = []
    for reg, exp_val in expected.items():
        if reg not in actual:
            continue  # register never appeared in the trace's final dump
        act_val = actual[reg]
        if abs(act_val - exp_val) > 1e-2:
            mismatches.append((reg, exp_val, act_val))

    return {
        "kernel_seed": kernel["team_seed"],
        "registers_checked": len(expected),
        "registers_found_in_trace": sum(1 for r in expected if r in actual),
        "mismatches": mismatches,
        "pass": len(mismatches) == 0,
    }


# ---------------------------------------------------------------------------
# Output writers
# ---------------------------------------------------------------------------

def write_occupancy_csv(parsed: dict, out_path: Path):
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["cycle", "tag", "busy", "op"])
        for cycle, tag, busy, op in parsed["occupancy"]:
            w.writerow([cycle, tag, int(busy), op])


def plot_occupancy(parsed: dict, out_path: Path):
    out_path.parent.mkdir(parents=True, exist_ok=True)
    tags = sorted({tag for _, tag, _, _ in parsed["occupancy"]})
    tag_index = {tag: i for i, tag in enumerate(tags)}

    fig, ax = plt.subplots(figsize=(10, 0.6 * len(tags) + 2))
    for cycle, tag, busy, _ in parsed["occupancy"]:
        if busy:
            ax.barh(tag_index[tag], 1, left=cycle - 0.5, height=0.6,
                    color="#2b6cb0", edgecolor="none")

    ax.set_yticks(list(tag_index.values()))
    ax.set_yticklabels(list(tag_index.keys()))
    ax.set_xlabel("Cycle")
    ax.set_title("Reservation-Station Occupancy Trace")
    ax.set_xlim(0.5, (parsed["total_cycles"] or 1) + 0.5)
    ax.grid(axis="x", linestyle=":", alpha=0.5)
    fig.tight_layout()
    fig.savefig(out_path, dpi=150)
    plt.close(fig)


def plot_ipc_comparison(tomasulo_ipc: float, inorder_ipc, out_path: Path):
    out_path.parent.mkdir(parents=True, exist_ok=True)
    labels = ["In-order\n(baseline)", "Tomasulo\n(out-of-order)"]
    values = [inorder_ipc if inorder_ipc is not None else 0.0, tomasulo_ipc]
    colors = ["#a0aec0", "#2b6cb0"]

    fig, ax = plt.subplots(figsize=(5, 4))
    bars = ax.bar(labels, values, color=colors)
    ax.axhline(1.0, color="black", linestyle="--", linewidth=1, alpha=0.6)
    ax.set_ylabel("IPC (instructions / cycle)")
    title = "IPC: Tomasulo vs. In-order"
    if inorder_ipc is None:
        title += "\n(in-order baseline not supplied yet -- see --inorder-ipc)"
    ax.set_title(title, fontsize=10)
    for bar, val in zip(bars, values):
        ax.text(bar.get_x() + bar.get_width() / 2, val, f"{val:.2f}",
                 ha="center", va="bottom")
    fig.tight_layout()
    fig.savefig(out_path, dpi=150)
    plt.close(fig)


# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

def main():
    here = Path(__file__).resolve()
    repo_root = here.parents[1]

    parser = argparse.ArgumentParser(description="Analyze a Tomasulo simulator trace log.")
    parser.add_argument("--trace-log", type=Path,
                         default=repo_root / "instructor_demo" / "demo_tomasulo_trace.log",
                         help="Trace log to parse (default: instructor demo trace, "
                              "for Week-1 pipeline validation).")
    parser.add_argument("--verify-kernel", type=Path, default=None,
                         help="Path to a datasets/kernel_seed_<seed>.json to "
                              "cross-check final register values against.")
    parser.add_argument("--inorder-ipc", type=float, default=None,
                         help="Measured in-order-baseline IPC, once available "
                              "(Week 3), for the comparison plot.")
    parser.add_argument("--out-dir", type=Path, default=repo_root / "results",
                         help="Root results/ directory (default: ../results).")
    args = parser.parse_args()

    if not args.trace_log.exists():
        sys.exit(f"ERROR: trace log not found: {args.trace_log}")

    parsed = parse_trace(args.trace_log)
    if not parsed["instructions"]:
        sys.exit(
            "ERROR: no 'Final Instruction Summary Table' found -- is this a "
            "completed trace log? (The simulator must run to completion.)"
        )

    metrics = compute_ipc(parsed)
    print(f"Trace          : {args.trace_log}")
    print(f"Instructions   : {metrics['num_instructions']}")
    print(f"Total cycles   : {metrics['total_cycles']}")
    print(f"IPC            : {metrics['ipc']}")
    print(f"CDB broadcasts : {metrics['cdb_broadcasts']}")
    print("RS occupancy %  :", metrics["reservation_station_occupancy_pct"])

    verify_result = None
    if args.verify_kernel:
        verify_result = verify_against_kernel(parsed, args.verify_kernel)
        status = "PASS" if verify_result["pass"] else "FAIL"
        print(f"Kernel verify   : {status} "
              f"({verify_result['registers_found_in_trace']}/"
              f"{verify_result['registers_checked']} registers checked)")
        if not verify_result["pass"]:
            for reg, exp, act in verify_result["mismatches"]:
                print(f"    MISMATCH {reg}: expected {exp}, got {act}")

    processed_dir = args.out_dir / "processed"
    figures_dir = args.out_dir / "figures"

    write_occupancy_csv(parsed, processed_dir / "rs_occupancy.csv")

    summary = {"metrics": metrics}
    if verify_result:
        summary["kernel_verification"] = verify_result
    (processed_dir / "ipc_summary.json").parent.mkdir(parents=True, exist_ok=True)
    (processed_dir / "ipc_summary.json").write_text(json.dumps(summary, indent=2))

    plot_occupancy(parsed, figures_dir / "rs_occupancy_trace.png")
    plot_ipc_comparison(metrics["ipc"], args.inorder_ipc, figures_dir / "ipc_comparison.png")

    print(f"\nWrote {processed_dir/'rs_occupancy.csv'}")
    print(f"Wrote {processed_dir/'ipc_summary.json'}")
    print(f"Wrote {figures_dir/'rs_occupancy_trace.png'}")
    print(f"Wrote {figures_dir/'ipc_comparison.png'}")


if __name__ == "__main__":
    main()
