import argparse
import csv
import json
import random
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
CONFIGS_DIR = REPO_ROOT / "configs"
DATASETS_DIR = REPO_ROOT / "datasets"

# Registers F0 is conventionally left as a constant/scratch zero register and
# is not used as a leg destination, matching common Tomasulo teaching examples.
FIRST_USABLE_REG = 1
NUM_ARCH_REGISTERS = 32


def load_json(path: Path) -> dict:
    if not path.exists():
        raise FileNotFoundError(
            f"Expected config file not found: {path}\n"
            f"Make sure you're running this from inside the cloned repo."
        )
    with path.open() as f:
        return json.load(f)


def resolve_seed(cli_seed: int | None) -> int:
    """Seed priority: --seed CLI override > configs/team_seed.json."""
    if cli_seed is not None:
        return cli_seed

    seed_cfg = load_json(CONFIGS_DIR / "team_seed.json")
    seed = seed_cfg.get("assigned_seed")
    if seed is None:
        raise ValueError(
            "configs/team_seed.json has assigned_seed = null.\n"
            "Ask your Project Manager for the instructor-assigned seed and "
            "fill it in (also fill team_number and date_assigned), then "
            "rerun this script.\n"
            "For local testing only, you can pass --seed <int> instead."
        )
    return int(seed)


def load_latencies() -> dict:
    lat_cfg = load_json(CONFIGS_DIR / "fu_latencies.json")
    return {
        "ADD_D": lat_cfg["ADD_D_latency_cycles"],
        "SUB_D": lat_cfg["SUB_D_latency_cycles"],
        "MUL_D": lat_cfg["MUL_D_latency_cycles"],
        "DIV_D": lat_cfg.get("DIV_D_latency_cycles"),
    }


def generate_kernel(seed: int, num_legs: int):
    """
    Returns (instructions, init_regs, meta) where:
      instructions: list of dicts, one per instruction, in program order
      init_regs:    dict {reg_index: float_value} for registers read before
                    being produced by the kernel itself
      meta:         dict of summary stats
    """
    rng = random.Random(seed)

    instructions = []
    init_regs = {}
    inst_id = 1

    # --- Parallel section: N independent legs ------------------------------
    # Each leg i uses three fresh source registers (distance, rate, base_fare)
    # and one fresh destination register for its cost, so no leg depends on
    # another leg's result. This is the exploitable-ILP part of the kernel.
    reg_cursor = FIRST_USABLE_REG
    leg_cost_regs = []

    for leg in range(num_legs):
        if reg_cursor + 3 >= NUM_ARCH_REGISTERS:
            raise ValueError(
                f"num_legs={num_legs} needs more registers than the 32 "
                f"available architectural registers support. Reduce --legs."
            )

        dist_reg, rate_reg, fare_reg, cost_reg = (
            reg_cursor, reg_cursor + 1, reg_cursor + 2, reg_cursor + 3
        )
        reg_cursor += 4

        # Plausible-looking trotro leg parameters (km, cedis/km, flat fare).
        distance_km = round(rng.uniform(1.5, 12.0), 2)
        rate_per_km = round(rng.uniform(1.2, 3.5), 2)
        base_fare = round(rng.uniform(2.0, 6.0), 2)

        init_regs[dist_reg] = distance_km
        init_regs[rate_reg] = rate_per_km
        init_regs[fare_reg] = base_fare

        # cost = distance * rate
        instructions.append({
            "inst_id": inst_id,
            "mnemonic": "MUL.D",
            "op_enum": "OP_MUL_D",
            "dest_reg": cost_reg,
            "src1_reg": dist_reg,
            "src2_reg": rate_reg,
            "phase": "parallel",
            "leg": leg,
        })
        inst_id += 1

        # cost = cost + base_fare
        instructions.append({
            "inst_id": inst_id,
            "mnemonic": "ADD.D",
            "op_enum": "OP_ADD_D",
            "dest_reg": cost_reg,
            "src1_reg": cost_reg,
            "src2_reg": fare_reg,
            "phase": "parallel",
            "leg": leg,
        })
        inst_id += 1

        leg_cost_regs.append(cost_reg)

    # --- Reduction section: strictly sequential accumulation ---------------
    # total_reg accumulates leg costs one at a time; each ADD.D depends on
    # the previous instruction's result, so this section has no ILP to
    # exploit -- IPC on this section should approach 1.0 (see project
    # brief, Sec. M, Expected Results).
    total_reg = reg_cursor
    reg_cursor += 1
    init_regs[total_reg] = 0.0

    prev_reg = total_reg
    for cost_reg in leg_cost_regs:
        instructions.append({
            "inst_id": inst_id,
            "mnemonic": "ADD.D",
            "op_enum": "OP_ADD_D",
            "dest_reg": total_reg,
            "src1_reg": prev_reg,
            "src2_reg": cost_reg,
            "phase": "reduction",
            "leg": None,
        })
        inst_id += 1
        prev_reg = total_reg  # every step writes back into total_reg

    num_parallel = sum(1 for i in instructions if i["phase"] == "parallel")
    num_reduction = sum(1 for i in instructions if i["phase"] == "reduction")
    total = len(instructions)

    meta = {
        "seed": seed,
        "num_legs": num_legs,
        "total_instructions": total,
        "num_parallel_instructions": num_parallel,
        "num_reduction_instructions": num_reduction,
        "ilp_ratio": round(num_parallel / total, 4),
        "total_register_reg_used_for_sum": total_reg,
        "functional_unit_latencies_cycles": load_latencies(),
        "note": (
            "ilp_ratio = independent (parallel-section) instructions / "
            "total instructions. Higher ratio => more headroom for "
            "Tomasulo's out-of-order issue to beat in-order issue."
        ),
    }

    return instructions, init_regs, meta


def write_outputs(instructions, init_regs, meta):
    DATASETS_DIR.mkdir(parents=True, exist_ok=True)

    kernel_path = DATASETS_DIR / "team_kernel.csv"
    with kernel_path.open("w", newline="") as f:
        writer = csv.DictWriter(
            f,
            fieldnames=["inst_id", "mnemonic", "op_enum", "dest_reg",
                        "src1_reg", "src2_reg", "phase", "leg"],
        )
        writer.writeheader()
        writer.writerows(instructions)

    init_regs_path = DATASETS_DIR / "team_kernel_init_regs.csv"
    with init_regs_path.open("w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["reg", "value"])
        for reg in sorted(init_regs):
            writer.writerow([f"F{reg}", init_regs[reg]])

    meta_path = DATASETS_DIR / "team_kernel_meta.json"
    with meta_path.open("w") as f:
        json.dump(meta, f, indent=2)

    return kernel_path, init_regs_path, meta_path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seed", type=int, default=None,
                         help="Override configs/team_seed.json (local testing only)")
    parser.add_argument("--legs", type=int, default=6,
                         help="Number of independent route legs in the "
                              "parallel section (default: 6)")
    args = parser.parse_args()

    seed = resolve_seed(args.seed)
    instructions, init_regs, meta = generate_kernel(seed, args.legs)
    kernel_path, init_regs_path, meta_path = write_outputs(instructions, init_regs, meta)

    print(f"Generated kernel for seed={seed}, legs={args.legs}")
    print(f"  {meta['total_instructions']} instructions "
          f"({meta['num_parallel_instructions']} parallel, "
          f"{meta['num_reduction_instructions']} reduction), "
          f"ILP ratio = {meta['ilp_ratio']}")
    print(f"  Wrote {kernel_path}")
    print(f"  Wrote {init_regs_path}")
    print(f"  Wrote {meta_path}")


if __name__ == "__main__":
    main()
