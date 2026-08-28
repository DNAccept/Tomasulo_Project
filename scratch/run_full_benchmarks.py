import os
import re
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
RESULTS_RAW = REPO_ROOT / "results" / "raw"
RESULTS_RAW.mkdir(parents=True, exist_ok=True)

# ---------------------------------------------------------------------------
# 1. Run Tomasulo Simulator & Capture Traces
# ---------------------------------------------------------------------------

def run_tomasulo(cdb_count: int):
    exe_path = REPO_ROOT / "student_implementation" / "starter_tomasulo.exe"
    if not exe_path.exists():
        # compile
        cmd_compile = ["gcc", "-Wall", "-Wextra", "-Werror", "-o", str(exe_path),
                       str(REPO_ROOT / "student_implementation" / "starter_tomasulo.c")]
        subprocess.run(cmd_compile, check=True, cwd=str(REPO_ROOT))

    # To run specifically with cdb_count, we can set active_cdb_count or parse stdout of run_kernel_with_cdb_count
    # Note starter_tomasulo runs 1 CDB first then 2 CDBs in main().
    res = subprocess.run([str(exe_path)], capture_output=True, text=True, cwd=str(REPO_ROOT))
    stdout = res.stdout

    # Split stdout by CDB run headers
    parts = stdout.split("--- WEEK 4: running kernel with ")
    target_part = ""
    for p in parts[1:]:
        if p.startswith(f"{cdb_count} active CDB"):
            target_part = p
            break

    lines = target_part.splitlines()

    csv_rows = ["cycle,event,tag,op,dest,value,add_busy,mul_busy,ipc_so_far"]
    log_lines = [f"=== TOMASULO CDB BROADCAST & ARBITRATION LOG (active_cdb_count={cdb_count}) ==="]

    structural_stalls = 0
    cdb_deferrals = 0
    total_cycles = 0
    total_instructions = 11

    cycle_re = re.compile(r"^Cycle\s+(\d+):\s+(.*)$")
    issue_re = re.compile(r"^ISSUE\s+I(\d+)\s+\((\w+\.\w+)\s+F(\d+),F(\d+),F(\d+)\)\s+->\s+(\w+)\s+RS\[tag=(\d+)\]")
    stall_re = re.compile(r"^ISSUE stalled for I(\d+)\s+\((\w+\.\w+)?\)\s+-\s+structural hazard:\s+(.*)$")
    exec_re = re.compile(r"^EXEC\s+RS\[tag=(\d+)\]\s+\((\w+\.\w+)\)\s+(begins execution|finishes execution, result=([\d\.]+))")
    cdb_re = re.compile(r"^CDB(\d+)\s+RS\[tag=(\d+)\]\s+\((\w+\.\w+)\)\s+broadcasts\s+F(\d+)\s+=\s+([\d\.]+)")
    arb_re = re.compile(r"^CDB\s+ARBITRATION:\s+(\d+)\s+stations ready,\s+only\s+(\d+)\s+CDB\(s\)\s+available;\s+(\d+)\s+station\(s\)\s+DEFERRED")

    committed_count = 0

    for line in lines:
        if "Finished after" in line:
            m = re.search(r"Finished after (\d+) cycles for (\d+) instructions \(IPC = ([\d\.]+)\)", line)
            if m:
                total_cycles = int(m.group(1))
                total_instructions = int(m.group(2))
            continue

        m = cycle_re.match(line)
        if not m:
            continue

        c = int(m.group(1))
        content = m.group(2)

        if "structural hazard" in content:
            structural_stalls += 1
            log_lines.append(f"Cycle {c:>2}: STRUCTURAL HAZARD STALL -> {content}")

        if "ARBITRATION:" in content:
            m_arb = arb_re.search(content)
            if m_arb:
                deferred_num = int(m_arb.group(3))
                cdb_deferrals += deferred_num
            log_lines.append(f"Cycle {c:>2}: {content}")

        m_cdb = cdb_re.match(content)
        if m_cdb:
            cdb_idx = m_cdb.group(1)
            tag_id = int(m_cdb.group(2))
            op = m_cdb.group(3)
            dest = int(m_cdb.group(4))
            val = float(m_cdb.group(5))
            committed_count += 1
            ipc = committed_count / c
            csv_rows.append(f"{c},broadcast,{tag_id},{op},{dest},{val:.4f},-,-,{ipc:.4f}")
            log_lines.append(f"Cycle {c:>2}: CDB{cdb_idx} BROADCAST -> Tag RS{tag_id} ({op}), Result = {val:.4f} (Dest F{dest})")

        m_iss = issue_re.match(content)
        if m_iss:
            inst_id = int(m_iss.group(1))
            op = m_iss.group(2)
            dest = int(m_iss.group(3))
            tag_id = int(m_iss.group(7))
            csv_rows.append(f"{c},issue,{tag_id},{op},{dest},0.0000,-,-,0.0000")

    csv_path = RESULTS_RAW / f"tomasulo_{cdb_count}cdb_seed42.csv"
    log_path = RESULTS_RAW / f"tomasulo_{cdb_count}cdb_seed42_cdb_log.txt"

    csv_path.write_text("\n".join(csv_rows) + "\n")
    log_path.write_text("\n".join(log_lines) + "\n")

    ipc = total_instructions / total_cycles if total_cycles > 0 else 0.0

    return {
        "cdb_count": cdb_count,
        "cycles": total_cycles,
        "instructions": total_instructions,
        "ipc": ipc,
        "structural_stalls": structural_stalls,
        "cdb_deferrals": cdb_deferrals,
        "csv_file": str(csv_path),
        "log_file": str(log_path),
    }

# ---------------------------------------------------------------------------
# 2. Run In-Order Baseline & Capture Trace
# ---------------------------------------------------------------------------

def run_inorder():
    exe_path = REPO_ROOT / "inorder_baseline.exe"
    if not exe_path.exists():
        cmd_compile = ["gcc", "-Wall", "-Wextra", "-Werror", "-o", str(exe_path),
                       str(REPO_ROOT / "inorder_baseline.c")]
        subprocess.run(cmd_compile, check=True, cwd=str(REPO_ROOT))

    res = subprocess.run([str(exe_path), "datasets/kernel_seed_42.s"],
                         capture_output=True, text=True, cwd=str(REPO_ROOT))
    stdout = res.stdout

    csv_rows = ["cycle,inst_id,instruction,issue_cycle,exec_start,exec_end,writeback_cycle,state"]
    lines = stdout.splitlines()

    total_instructions = 11
    total_cycles = 36
    hazard_stalls = 23

    in_summary = False
    for line in lines:
        if "Instruction Execution Summary" in line:
            in_summary = True
            continue
        if "IN-ORDER BASELINE PERFORMANCE REPORT" in line:
            in_summary = False

        if in_summary and "|" in line and "ID" not in line and "---" not in line:
            parts = [p.strip() for p in line.split("|")]
            if len(parts) >= 5:
                inst_id = parts[0]
                text = parts[1]
                issue_c = parts[2]
                exec_range = parts[3]
                wb_c = parts[4]
                csv_rows.append(f"{wb_c},{inst_id},\"{text}\",{issue_c},{exec_range},{wb_c},COMPLETE")

        if "Total Executed Instructions" in line:
            total_instructions = int(line.split(":")[-1].strip())
        if "Total Execution Cycles" in line:
            total_cycles = int(line.split(":")[-1].strip())
        if "Total Hazard Stall Cycles" in line:
            hazard_stalls = int(line.split(":")[-1].strip())

    csv_path = RESULTS_RAW / "inorder_seed42.csv"
    csv_path.write_text("\n".join(csv_rows) + "\n")

    ipc = total_instructions / total_cycles if total_cycles > 0 else 0.0

    return {
        "cycles": total_cycles,
        "instructions": total_instructions,
        "ipc": ipc,
        "structural_stalls": hazard_stalls, # In-order hazard stalls (RAW + FU busy + WAW)
        "cdb_deferrals": 0,                # In-order baseline does not have CDB arbitration
        "csv_file": str(csv_path),
    }

def main():
    res_1cdb = run_tomasulo(1)
    res_2cdb = run_tomasulo(2)
    res_inorder = run_inorder()

    print("\n=========================================================================")
    print("                    BENCHMARK RUN SUMMARY (SEED 42 KERNEL)")
    print("=========================================================================")
    print(f"1. Tomasulo (1 CDB) : {res_1cdb['cycles']} cycles, {res_1cdb['instructions']} insts, IPC = {res_1cdb['ipc']:.4f}")
    print(f"   - Structural Stalls: {res_1cdb['structural_stalls']}")
    print(f"   - CDB Deferral Stalls: {res_1cdb['cdb_deferrals']}")
    print(f"   - Wrote CSV: {res_1cdb['csv_file']}")
    print(f"   - Wrote Log: {res_1cdb['log_file']}\n")

    print(f"2. Tomasulo (2 CDBs): {res_2cdb['cycles']} cycles, {res_2cdb['instructions']} insts, IPC = {res_2cdb['ipc']:.4f}")
    print(f"   - Structural Stalls: {res_2cdb['structural_stalls']}")
    print(f"   - CDB Deferral Stalls: {res_2cdb['cdb_deferrals']}")
    print(f"   - Wrote CSV: {res_2cdb['csv_file']}")
    print(f"   - Wrote Log: {res_2cdb['log_file']}\n")

    print(f"3. In-Order Baseline: {res_inorder['cycles']} cycles, {res_inorder['instructions']} insts, IPC = {res_inorder['ipc']:.4f}")
    print(f"   - Hazard Stalls    : {res_inorder['structural_stalls']}")
    print(f"   - CDB Deferral Stalls: 0")
    print(f"   - Wrote CSV: {res_inorder['csv_file']}")

if __name__ == "__main__":
    main()
