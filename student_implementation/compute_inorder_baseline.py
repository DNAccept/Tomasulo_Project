import csv
import json
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
DATASETS_DIR = REPO_ROOT / "datasets"
CONFIGS_DIR = REPO_ROOT / "configs"
RESULTS_PROCESSED = REPO_ROOT / "results" / "processed"


def load_kernel(path: Path) -> list[dict]:
    if not path.exists():
        raise FileNotFoundError(
            f"{path} not found. Run gen_tomasulo_kernel.py first (Week 1 deliverable)."
        )
    with path.open() as f:
        return list(csv.DictReader(f))


def load_latencies(path: Path) -> dict:
    with path.open() as f:
        cfg = json.load(f)
    return {
        "ADD.D": cfg["ADD_D_latency_cycles"],
        "SUB.D": cfg["SUB_D_latency_cycles"],
        "MUL.D": cfg["MUL_D_latency_cycles"],
        "DIV.D": cfg.get("DIV_D_latency_cycles"),
    }


def compute_inorder_ipc(instructions: list[dict], latencies: dict) -> dict:
    breakdown = []
    total_cycles = 0

    for inst in instructions:
        mnemonic = inst["mnemonic"]
        latency = latencies.get(mnemonic)
        if latency is None:
            raise ValueError(
                f"No latency configured for {mnemonic} (inst_id={inst['inst_id']}). "
                f"Check configs/fu_latencies.json."
            )
        total_cycles += latency
        breakdown.append({
            "inst_id": int(inst["inst_id"]),
            "mnemonic": mnemonic,
            "latency_cycles": latency,
            "cumulative_cycles": total_cycles,
        })

    total_instructions = len(instructions)
    ipc = round(total_instructions / total_cycles, 4)

    return {
        "total_instructions": total_instructions,
        "total_cycles": total_cycles,
        "ipc_inorder": ipc,
        "model": "single-issue, strictly sequential completion (no overlap)",
        "per_instruction_breakdown": breakdown,
    }


def main():
    instructions = load_kernel(DATASETS_DIR / "team_kernel.csv")
    latencies = load_latencies(CONFIGS_DIR / "fu_latencies.json")

    result = compute_inorder_ipc(instructions, latencies)

    RESULTS_PROCESSED.mkdir(parents=True, exist_ok=True)
    out_path = RESULTS_PROCESSED / "inorder_baseline.json"
    out_path.write_text(json.dumps(result, indent=2))

    print(f"In-order baseline: {result['total_instructions']} instructions, "
          f"{result['total_cycles']} cycles -> IPC = {result['ipc_inorder']}")
    print(f"Wrote {out_path}")


if __name__ == "__main__":
    main()
