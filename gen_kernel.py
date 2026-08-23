#!/usr/bin/env python3
"""
gen_kernel.py - Seeded Floating-Point Kernel Generator for Trotro Route-Cost Optimization.

CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
Project 5: Tomasulo on the Trotro Network

Workload Pattern:
1. Parallel Phase: Independent per-route distance/cost computations using ADD.D and MUL.D.
   Includes embedded WAR-adjacent pattern: ADD.D F2, F4, F6 followed by MUL.D F2, F2, F8.
2. Sequential Phase: Weighted-sum reduction accumulating route costs (true RAW dependency chain).
"""

import json
import os
import sys

def load_seed(config_path="configs/team_seed.json"):
    if os.path.exists(config_path):
        try:
            with open(config_path, "r") as f:
                data = json.load(f)
                return data.get("assigned_seed", 31505)
        except Exception:
            pass
    return 31505

class SimpleLCG:
    """Simple linear congruential generator for reproducible kernel generation."""
    def __init__(self, seed):
        self.state = seed & 0xFFFFFFFF

    def next_u32(self):
        self.state = (1103515245 * self.state + 12345) & 0x7FFFFFFF
        return self.state

    def randint(self, a, b):
        return a + (self.next_u32() % (b - a + 1))

def generate_trotro_kernel(seed=31505, num_routes=4):
    lcg = SimpleLCG(seed)
    instructions = []
    inst_id = 1

    # Mandatory WAR-adjacent test pattern in Route 1:
    # ADD.D F2, F4, F6 followed immediately by MUL.D F2, F2, F8
    instructions.append({
        "id": inst_id,
        "op": "ADD.D",
        "dest": 2, "src1": 4, "src2": 6,
        "text": f"{inst_id:2d} ADD.D 2 4 6 ADD.D F2, F4, F6 ; Route 1 base distance"
    })
    inst_id += 1

    instructions.append({
        "id": inst_id,
        "op": "MUL.D",
        "dest": 2, "src1": 2, "src2": 8,
        "text": f"{inst_id:2d} MUL.D 2 2 8 MUL.D F2, F2, F8 ; Route 1 cost factor (WAR on F2)"
    })
    inst_id += 1

    # Generate parallel distance/cost calculations for additional routes
    route_cost_regs = [2]
    
    # We use even registers F10, F12, F14, F16, etc.
    available_regs = [r for r in range(10, 30, 2)]
    
    for r in range(2, num_routes + 1):
        if len(available_regs) < 3:
            break
        dest_reg = available_regs.pop(0)
        s1 = available_regs.pop(0)
        s2 = available_regs.pop(0)

        # Independent route distance
        instructions.append({
            "id": inst_id,
            "op": "ADD.D",
            "dest": dest_reg, "src1": s1, "src2": s2,
            "text": f"{inst_id:2d} ADD.D {dest_reg} {s1} {s2} ADD.D F{dest_reg}, F{s1}, F{s2} ; Route {r} distance"
        })
        inst_id += 1

        # Independent route cost multiplier
        cost_reg = dest_reg
        mult_src = (dest_reg + 2) % 30
        instructions.append({
            "id": inst_id,
            "op": "MUL.D",
            "dest": cost_reg, "src1": cost_reg, "src2": mult_src,
            "text": f"{inst_id:2d} MUL.D {cost_reg} {cost_reg} {mult_src} MUL.D F{cost_reg}, F{cost_reg}, F{mult_src} ; Route {r} route cost"
        })
        inst_id += 1

        route_cost_regs.append(cost_reg)

    # Sequential reduction chain (weighted sum of route costs -> true RAW chain)
    accum_reg = 30
    weight_reg = 31
    
    for idx, r_reg in enumerate(route_cost_regs):
        if idx == 0:
            instructions.append({
                "id": inst_id,
                "op": "ADD.D",
                "dest": accum_reg, "src1": r_reg, "src2": 0,
                "text": f"{inst_id:2d} ADD.D {accum_reg} {r_reg} 0 ADD.D F{accum_reg}, F{r_reg}, F0 ; Accumulate init"
            })
            inst_id += 1
        else:
            instructions.append({
                "id": inst_id,
                "op": "ADD.D",
                "dest": accum_reg, "src1": accum_reg, "src2": r_reg,
                "text": f"{inst_id:2d} ADD.D {accum_reg} {accum_reg} {r_reg} ADD.D F{accum_reg}, F{accum_reg}, F{r_reg} ; Accumulate Route {idx+1}"
            })
            inst_id += 1

    # Final weighted reduction
    instructions.append({
        "id": inst_id,
        "op": "MUL.D",
        "dest": accum_reg, "src1": accum_reg, "src2": weight_reg,
        "text": f"{inst_id:2d} MUL.D {accum_reg} {accum_reg} {weight_reg} MUL.D F{accum_reg}, F{accum_reg}, F{weight_reg} ; Weighted route network reduction"
    })
    inst_id += 1

    return instructions

def main():
    seed = load_seed()
    if len(sys.argv) > 1:
        try:
            seed = int(sys.argv[1])
        except ValueError:
            pass

    instructions = generate_trotro_kernel(seed=seed)
    
    output_dir = "datasets"
    os.makedirs(output_dir, exist_ok=True)
    out_file = os.path.join(output_dir, "trotro_kernel.txt")

    with open(out_file, "w") as f:
        for inst in instructions:
            f.write(f"{inst['text']}\n")

    print(f"Generated {len(instructions)} trotro route-cost instructions using seed {seed} -> {out_file}")

if __name__ == "__main__":
    main()
