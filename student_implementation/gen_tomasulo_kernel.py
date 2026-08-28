import argparse
import json
import random
import sys
from pathlib import Path

# ---------------------------------------------------------------------------
# Configuration
# ---------------------------------------------------------------------------

# Register file layout. F0 is conventionally left as the "always 0.0" /
# scratch register and is never used as a destination here, mirroring
# common ISA convention and keeping F0 free for the C team's own tests.
FIRST_INPUT_REG = 2     # F2 upward reserved for inputs (distance/congestion/base_fare)
FIRST_TEMP_REG = 20      # F20 upward reserved for per-leg cost/fare temporaries
TOTAL_REG = 30            # F30 holds the final running total (sequential chain)
MAX_REG = 31


def load_seed(seed_file: Path) -> int:
    """Read the team's assigned seed from configs/team_seed.json.

    Fails loudly rather than silently defaulting, because a silently-wrong
    seed breaks reproducibility for the whole team (Project 5 §G).
    """
    if not seed_file.exists():
        sys.exit(
            f"ERROR: seed file not found at {seed_file}\n"
            "Ask the Project Manager for the instructor-assigned seed and "
            "fill it into configs/team_seed.json first."
        )
    data = json.loads(seed_file.read_text())
    seed = data.get("assigned_seed")
    if seed is None:
        sys.exit(
            f"ERROR: {seed_file} has \"assigned_seed\": null.\n"
            "Fill in your team's instructor-assigned seed (an integer) "
            "before generating the kernel."
        )
    return int(seed)


def freg(n: int) -> str:
    if n > MAX_REG:
        raise ValueError(f"Register F{n} exceeds MAX_REG=F{MAX_REG}; reduce --legs.")
    return f"F{n}"


# ---------------------------------------------------------------------------
# Kernel generation
# ---------------------------------------------------------------------------

def generate_kernel(seed: int, num_legs: int):
    """Build the instruction list, initial register values, and the
    reference (in-order, sequential) final register values.

    Because the dependency graph is a pure DAG with no register reuse
    across legs, the *numerical* result is identical no matter what order
    a correct out-of-order machine executes independent instructions in --
    which is exactly the property that makes this a valid correctness
    oracle for the C/C++ Lead's simulator (Project 5 §G "Functional"
    requirement, §M "Expected Results").
    """
    rng = random.Random(seed)

    initial_regs = {}   # register -> float value pre-loaded in the reg file
    instructions = []    # ordered program (this IS the program order Tomasulo issues in)
    inst_id = 0

    def next_id():
        nonlocal inst_id
        inst_id += 1
        return inst_id

    # --- Per-leg register assignment -------------------------------------
    # 3 input registers per leg (distance, congestion, base_fare) + 1 temp
    # (cost) + 1 temp (fare). Chosen to comfortably fit inside F2..F31 for
    # num_legs up to ~5 with room to spare; the script errors clearly if a
    # team asks for more legs than the register file can hold.
    legs = []
    for i in range(num_legs):
        dist_reg = freg(FIRST_INPUT_REG + 3 * i)
        cong_reg = freg(FIRST_INPUT_REG + 3 * i + 1)
        fare_reg = freg(FIRST_INPUT_REG + 3 * i + 2)
        cost_reg = freg(FIRST_TEMP_REG + 2 * i)
        fareout_reg = freg(FIRST_TEMP_REG + 2 * i + 1)
        legs.append((dist_reg, cong_reg, fare_reg, cost_reg, fareout_reg))

    # Seeded, but plausible, real-world-ish values (km, congestion multiplier,
    # base fare in GHS) so the trace reads naturally at the defence.
    for dist_reg, cong_reg, fare_reg, _, _ in legs:
        initial_regs[dist_reg] = round(rng.uniform(1.5, 12.0), 2)     # km
        initial_regs[cong_reg] = round(rng.uniform(1.0, 2.5), 2)      # congestion multiplier
        initial_regs[fare_reg] = round(rng.uniform(2.0, 5.0), 2)      # GHS base fare

    # --- PARALLEL SECTION: independent MUL.D / ADD.D per leg -------------
    # Instructions from *different* legs share no registers, so a
    # Tomasulo machine can have all of them in flight at once, limited
    # only by reservation-station count (Project 5 §L "Independent
    # variables": reservation-station count, CDB width).
    for dist_reg, cong_reg, fare_reg, cost_reg, fareout_reg in legs:
        instructions.append({
            "id": next_id(), "op": "MUL.D",
            "dest": cost_reg, "src1": dist_reg, "src2": cong_reg,
            "phase": "parallel",
            "text": f"MUL.D {cost_reg}, {dist_reg}, {cong_reg}",
        })
        instructions.append({
            "id": next_id(), "op": "ADD.D",
            "dest": fareout_reg, "src1": cost_reg, "src2": fare_reg,
            "phase": "parallel",
            "text": f"ADD.D {fareout_reg}, {cost_reg}, {fare_reg}",
        })

    # --- SEQUENTIAL SECTION: strict reduction chain -----------------------
    # total = fare_0 ; total = total + fare_1 ; total = total + fare_2 ; ...
    # Each instruction's src1 is the PREVIOUS instruction's dest, so this
    # chain is inherently non-parallelisable -- IPC here should approach
    # 1.0 even with unlimited reservation stations (Project 5 §M).
    total_reg = freg(TOTAL_REG)
    running_reg = legs[0][4]  # first leg's fareout register seeds the total
    for k in range(1, num_legs):
        fareout_reg = legs[k][4]
        dest_reg = total_reg if k == num_legs - 1 else freg(FIRST_TEMP_REG + 2 * num_legs + k)
        instructions.append({
            "id": next_id(), "op": "ADD.D",
            "dest": dest_reg, "src1": running_reg, "src2": fareout_reg,
            "phase": "sequential",
            "text": f"ADD.D {dest_reg}, {running_reg}, {fareout_reg}",
        })
        running_reg = dest_reg
    if num_legs == 1:
        # Degenerate single-leg case: "total" is just that leg's fare.
        total_reg = legs[0][4]

    # --- Reference (in-order) evaluation for correctness checking --------
    reg_file = dict(initial_regs)
    for instr in instructions:
        a = reg_file[instr["src1"]]
        b = reg_file[instr["src2"]]
        reg_file[instr["dest"]] = (a * b) if instr["op"] == "MUL.D" else (a + b)
    expected_final = {r: round(v, 6) for r, v in reg_file.items()}

    # --- ILP bookkeeping (Project 5 §K "known, team-specific ratio") -----
    n_parallel = sum(1 for i in instructions if i["phase"] == "parallel")
    n_sequential = sum(1 for i in instructions if i["phase"] == "sequential")
    ilp_ratio = n_parallel / len(instructions)

    kernel = {
        "team_seed": seed,
        "num_legs": num_legs,
        "description": "Trotro route-cost optimisation kernel: per-leg "
                        "cost/fare are independent (parallel section), "
                        "final total is a strict sequential reduction.",
        "initial_registers": initial_regs,
        "instructions": instructions,
        "expected_final_registers": expected_final,
        "total_price_register": total_reg,
        "ilp_stats": {
            "num_instructions": len(instructions),
            "num_parallel_section": n_parallel,
            "num_sequential_section": n_sequential,
            "parallel_ilp_ratio": round(ilp_ratio, 4),
        },
    }
    return kernel


# ---------------------------------------------------------------------------
# Output writers
# ---------------------------------------------------------------------------

def write_json(kernel: dict, out_dir: Path) -> Path:
    out_dir.mkdir(parents=True, exist_ok=True)
    path = out_dir / f"kernel_seed_{kernel['team_seed']}.json"
    path.write_text(json.dumps(kernel, indent=2))
    return path


def write_asm(kernel: dict, out_dir: Path) -> Path:
    out_dir.mkdir(parents=True, exist_ok=True)
    path = out_dir / f"kernel_seed_{kernel['team_seed']}.s"
    lines = []
    lines.append(f"# Trotro route-optimisation kernel -- team seed {kernel['team_seed']}")
    lines.append(f"# Generated by gen_tomasulo_kernel.py -- DO NOT HAND-EDIT")
    lines.append(f"# {kernel['num_legs']} legs | "
                 f"{kernel['ilp_stats']['num_instructions']} instructions | "
                 f"parallel ILP ratio = {kernel['ilp_stats']['parallel_ilp_ratio']}")
    lines.append("")
    lines.append("# --- Initial register file ---")
    for reg, val in kernel["initial_registers"].items():
        lines.append(f"#   {reg} = {val}")
    lines.append("")
    lines.append("# --- Program (issue order) ---")
    for instr in kernel["instructions"]:
        tag = "P" if instr["phase"] == "parallel" else "S"
        lines.append(f"{instr['id']:>3}  [{tag}]  {instr['text']}")
    lines.append("")
    lines.append("# --- Expected final register values (reference, in-order) ---")
    for reg, val in kernel["expected_final_registers"].items():
        if reg in kernel["initial_registers"]:
            continue
        lines.append(f"#   {reg} = {val}")
    lines.append("")
    lines.append(f"#   TOTAL PRICE -> {kernel['total_price_register']} = "
                 f"{kernel['expected_final_registers'][kernel['total_price_register']]}")
    path.write_text("\n".join(lines) + "\n")
    return path


def main():
    parser = argparse.ArgumentParser(description="Generate the team's seeded Tomasulo kernel.")
    parser.add_argument("--seed-file", type=Path,
                         default=Path(__file__).resolve().parents[1] / "configs" / "team_seed.json",
                         help="Path to configs/team_seed.json (default: ../configs/team_seed.json)")
    parser.add_argument("--legs", type=int, default=4,
                         help="Number of independent route legs (default: 4). "
                              "Total instructions = 2*legs + (legs-1).")
    parser.add_argument("--out-dir", type=Path,
                         default=Path(__file__).resolve().parents[1] / "datasets",
                         help="Output directory (default: ../datasets)")
    args = parser.parse_args()

    seed = load_seed(args.seed_file)
    kernel = generate_kernel(seed, args.legs)

    json_path = write_json(kernel, args.out_dir)
    asm_path = write_asm(kernel, args.out_dir)

    stats = kernel["ilp_stats"]
    print(f"Generated kernel for seed {seed} ({args.legs} legs)")
    print(f"  Instructions       : {stats['num_instructions']}")
    print(f"  Parallel section    : {stats['num_parallel_section']}")
    print(f"  Sequential section  : {stats['num_sequential_section']}")
    print(f"  Parallel ILP ratio  : {stats['parallel_ilp_ratio']}")
    print(f"  Wrote               : {json_path}")
    print(f"  Wrote               : {asm_path}")


if __name__ == "__main__":
    main()
