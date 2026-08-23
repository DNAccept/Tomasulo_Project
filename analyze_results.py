#!/usr/bin/env python3
"""
analyze_results.py - Companion IPC Analysis & Visualization Script.

Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
Project 5: Tomasulo on the Trotro Network

Tasks:
1. Calls gen_kernel.py to generate reproducible trotro kernel.
2. Compiles and executes both tomasulo_sim.exe and inorder_baseline.exe.
3. Parses output metrics (Instructions, Cycles, IPC, Stalls).
4. Displays side-by-side terminal comparison and ASCII bar chart.
5. Exports results to results/ipc_comparison.csv.
"""

import csv
import os
import re
import subprocess
import sys

def run_command(cmd_str):
    res = subprocess.run(cmd_str, shell=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    return res.stdout, res.stderr, res.returncode

def parse_tomasulo_output(stdout_str):
    insts = 0
    cycles = 0
    stalls = 0
    ipc = 0.0

    m_insts = re.search(r"Total Executed Instructions\s*:\s*(\d+)", stdout_str)
    m_cycles = re.search(r"Total Execution Cycles\s*:\s*(\d+)", stdout_str)
    m_stalls = re.search(r"Structural Hazard Stalls\s*:\s*(\d+)", stdout_str)
    m_ipc = re.search(r"Tomasulo Measured IPC\s*:\s*([\d\.]+)", stdout_str)

    if m_insts: insts = int(m_insts.group(1))
    if m_cycles: cycles = int(m_cycles.group(1))
    if m_stalls: stalls = int(m_stalls.group(1))
    if m_ipc: ipc = float(m_ipc.group(1))

    return {"instructions": insts, "cycles": cycles, "stalls": stalls, "ipc": ipc}

def parse_inorder_output(stdout_str):
    insts = 0
    cycles = 0
    stalls = 0
    ipc = 0.0

    m_insts = re.search(r"Total Executed Instructions\s*:\s*(\d+)", stdout_str)
    m_cycles = re.search(r"Total Execution Cycles\s*:\s*(\d+)", stdout_str)
    m_stalls = re.search(r"Total Hazard Stall Cycles\s*:\s*(\d+)", stdout_str)
    m_ipc = re.search(r"In-Order Measured IPC\s*:\s*([\d\.]+)", stdout_str)

    if m_insts: insts = int(m_insts.group(1))
    if m_cycles: cycles = int(m_cycles.group(1))
    if m_stalls: stalls = int(m_stalls.group(1))
    if m_ipc: ipc = float(m_ipc.group(1))

    return {"instructions": insts, "cycles": cycles, "stalls": stalls, "ipc": ipc}

def render_ascii_bar(tomasulo_ipc, inorder_ipc, max_width=40):
    max_val = max(tomasulo_ipc, inorder_ipc, 0.001)
    t_width = int((tomasulo_ipc / max_val) * max_width)
    i_width = int((inorder_ipc / max_val) * max_width)

    print("\n--- IPC VISUAL COMPARISON ---")
    print(f"Tomasulo Out-of-Order: [{'#' * t_width}{' ' * (max_width - t_width)}] {tomasulo_ipc:.4f}")
    print(f"In-Order Baseline    : [{'#' * i_width}{' ' * (max_width - i_width)}] {inorder_ipc:.4f}")
    print("-----------------------------\n")

def main():
    print("========================================================================")
    print("      TROTRO NETWORK ARCHITECTURE BENCHMARK & PERFORMANCE ANALYSIS     ")
    print("========================================================================")

    # 1. Generate kernel
    os.system(f"{sys.executable} gen_kernel.py")
    kernel_file = os.path.join("datasets", "trotro_kernel.txt")

    # 2. Ensure executables exist
    if not os.path.exists("tomasulo_sim.exe"):
        print("Compiling tomasulo_sim.exe...")
        run_command("gcc -Wall -Wextra -o tomasulo_sim.exe tomasulo_sim.c student_implementation/src/tomasulo_sim.c")
    if not os.path.exists("inorder_baseline.exe"):
        print("Compiling inorder_baseline.exe...")
        run_command("gcc -Wall -Wextra -o inorder_baseline.exe inorder_baseline.c")

    # 3. Run Tomasulo Simulator
    print(f"\nRunning Tomasulo Simulator on {kernel_file}...")
    t_stdout, t_stderr, t_code = run_command(f".\\tomasulo_sim.exe {kernel_file}")
    t_data = parse_tomasulo_output(t_stdout)

    # 4. Run In-Order Baseline
    print(f"Running In-Order Baseline on {kernel_file}...")
    i_stdout, i_stderr, i_code = run_command(f".\\inorder_baseline.exe {kernel_file}")
    i_data = parse_inorder_output(i_stdout)

    # Calculate Speedup
    speedup = (t_data["ipc"] / i_data["ipc"]) if i_data["ipc"] > 0 else 1.0
    cycle_reduction = ((i_data["cycles"] - t_data["cycles"]) / i_data["cycles"] * 100.0) if i_data["cycles"] > 0 else 0.0

    print("\n========================================================================")
    print("                     SIDE-BY-SIDE PERFORMANCE SUMMARY                   ")
    print("========================================================================")
    print(f"{'Metric':<30} | {'Tomasulo (OoO)':<18} | {'In-Order Baseline':<18}")
    print("-" * 72)
    print(f"{'Executed Instructions':<30} | {t_data['instructions']:<18} | {i_data['instructions']:<18}")
    print(f"{'Total Execution Cycles':<30} | {t_data['cycles']:<18} | {i_data['cycles']:<18}")
    print(f"{'Stall Cycles':<30} | {t_data['stalls']:<18} | {i_data['stalls']:<18}")
    print(f"{'Instructions Per Cycle (IPC)':<30} | {t_data['ipc']:<18.4f} | {i_data['ipc']:<18.4f}")
    print("-" * 72)
    print(f"Tomasulo Speedup vs In-Order : {speedup:.2f}x ({cycle_reduction:.1f}% cycle reduction)")

    render_ascii_bar(t_data["ipc"], i_data["ipc"])

    # 5. Export CSV
    os.makedirs("results", exist_ok=True)
    csv_path = os.path.join("results", "ipc_comparison.csv")
    with open(csv_path, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["Metric", "Tomasulo_OoO", "InOrder_Baseline", "Speedup", "Cycle_Reduction_Pct"])
        writer.writerow(["Instructions", t_data["instructions"], i_data["instructions"], f"{speedup:.4f}", f"{cycle_reduction:.2f}"])
        writer.writerow(["Execution_Cycles", t_data["cycles"], i_data["cycles"], "", ""])
        writer.writerow(["Stall_Cycles", t_data["stalls"], i_data["stalls"], "", ""])
        writer.writerow(["IPC", f"{t_data['ipc']:.4f}", f"{i_data['ipc']:.4f}", "", ""])

    print(f"Exported performance benchmark CSV -> {csv_path}")

if __name__ == "__main__":
    main()
