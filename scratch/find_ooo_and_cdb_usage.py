# Script to analyze out-of-order execution pairs and CDB channel utilization
import re
import subprocess
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
EXE_PATH = REPO_ROOT / "student_implementation" / "starter_tomasulo.exe"

# Run starter_tomasulo and capture full output
res = subprocess.run([str(EXE_PATH)], capture_output=True, text=True, cwd=str(REPO_ROOT))
stdout = res.stdout

def analyze_part(part_text, cdb_count):
    lines = part_text.splitlines()

    # Track inst lifecycle: id -> {text, issue_cycle, exec_start, exec_end, wb_cycle}
    insts = {}
    cdb_broadcasts_per_cycle = {} # cycle -> list of (tag, dest, val)

    cycle_re = re.compile(r"^Cycle\s+(\d+):\s+(.*)$")
    issue_re = re.compile(r"^ISSUE\s+I(\d+)\s+\((\w+\.\w+)\s+F(\d+),F(\d+),F(\d+)\)")
    exec_start_re = re.compile(r"^EXEC\s+RS\[tag=(\d+)\]\s+\((\w+\.\w+)\)\s+begins execution")
    exec_end_re = re.compile(r"^EXEC\s+RS\[tag=(\d+)\]\s+\((\w+\.\w+)\)\s+finishes execution, result=([\d\.]+)")
    cdb_re = re.compile(r"^CDB(\d+)\s+RS\[tag=(\d+)\]\s+\((\w+\.\w+)\)\s+broadcasts\s+F(\d+)\s+=\s+([\d\.]+)")

    for line in lines:
        m = cycle_re.match(line)
        if not m:
            continue
        c = int(m.group(1))
        content = m.group(2)

        m_iss = issue_re.match(content)
        if m_iss:
            i_id = int(m_iss.group(1))
            op = m_iss.group(2)
            dest = int(m_iss.group(3))
            src1 = int(m_iss.group(4))
            src2 = int(m_iss.group(5))
            insts[i_id] = {
                "id": i_id,
                "text": f"{op} F{dest}, F{src1}, F{src2}",
                "op": op,
                "issue_cycle": c,
                "exec_start": None,
                "exec_end": None,
                "wb_cycle": None
            }

        m_cdb = cdb_re.match(content)
        if m_cdb:
            cdb_id = int(m_cdb.group(1))
            tag = int(m_cdb.group(2))
            op = m_cdb.group(3)
            dest = int(m_cdb.group(4))
            val = float(m_cdb.group(5))

            if c not in cdb_broadcasts_per_cycle:
                cdb_broadcasts_per_cycle[c] = []
            cdb_broadcasts_per_cycle[c].append((cdb_id, tag, op, dest, val))

            # Match to instruction by dest/op
            for i_id in sorted(insts.keys()):
                if insts[i_id]["op"] == op and insts[i_id]["wb_cycle"] is None:
                    # check if destination matches
                    if f"F{dest}," in insts[i_id]["text"]:
                        insts[i_id]["wb_cycle"] = c
                        break

    print(f"\n=========================================================================")
    print(f"             ANALYSIS FOR active_cdb_count = {cdb_count}")
    print(f"=========================================================================")

    print("\n1. Instruction Lifecycle Timestamps:")
    print(f"{'ID':<4} | {'Instruction':<24} | {'Issue':<6} | {'Writeback':<10}")
    print("-" * 50)
    for i_id in sorted(insts.keys()):
        info = insts[i_id]
        print(f"I{info['id']:<3} | {info['text']:<24} | {info['issue_cycle']:<6} | {info['wb_cycle']}")

    # Find out-of-order writeback pairs: i1 issued before i2, but writeback(i2) < writeback(i1)
    ooo_pairs = []
    ids = sorted(insts.keys())
    for i in range(len(ids)):
        for j in range(i + 1, len(ids)):
            id1 = ids[i]
            id2 = ids[j]
            info1 = insts[id1]
            info2 = insts[id2]
            if info1["issue_cycle"] < info2["issue_cycle"]:
                if info1["wb_cycle"] is not None and info2["wb_cycle"] is not None:
                    if info2["wb_cycle"] < info1["wb_cycle"]:
                        ooo_pairs.append((info1, info2))

    print(f"\n2. Out-of-Order Execution Pairs (Issue(I1) < Issue(I2), but WB(I2) < WB(I1)):")
    if ooo_pairs:
        for info1, info2 in ooo_pairs:
            print(f"  * OUT-OF-ORDER PAIR DETECTED:")
            print(f"    - Earlier Issued : I{info1['id']} ({info1['text']}) -> Issued Cycle {info1['issue_cycle']}, Writeback Cycle {info1['wb_cycle']}")
            print(f"    - Later Issued   : I{info2['id']} ({info2['text']}) -> Issued Cycle {info2['issue_cycle']}, Writeback Cycle {info2['wb_cycle']}")
            print(f"    - Out-of-Order Delta: I{info2['id']} completed {info1['wb_cycle'] - info2['wb_cycle']} cycle(s) BEFORE I{info1['id']}!")
    else:
        print("  * None detected in this run.")

    # Analyze CDB utilization
    print(f"\n3. CDB Parallel Utilization:")
    multi_cdb_cycles = [c for c, b in cdb_broadcasts_per_cycle.items() if len(b) > 1]
    if multi_cdb_cycles:
        print(f"  * Dual-CDB parallel broadcasts occurred on cycle(s): {multi_cdb_cycles}")
        for c in multi_cdb_cycles:
            print(f"    - Cycle {c}: {len(cdb_broadcasts_per_cycle[c])} broadcasts -> {cdb_broadcasts_per_cycle[c]}")
    else:
        print("  * Zero cycles used both CDBs simultaneously. Maximum active CDBs used in any single cycle = 1.")

parts = stdout.split("--- WEEK 4: running kernel with ")
analyze_part(parts[1], 1)
analyze_part(parts[2], 2)
