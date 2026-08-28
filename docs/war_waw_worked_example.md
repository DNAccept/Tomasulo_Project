# WAR & WAW Hazard Elimination — Cycle-by-Cycle Worked Example

**Course:** CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design  
**Project:** Project 5 — Tomasulo on the Trotro Network  
**Target Specification:** Ground-Truth Cycle Trace for C/C++ Simulator Verification  
**File Location:** [`docs/war_waw_worked_example.md`](file:///c:/Workspace/tomasulo-trotro-network/docs/war_waw_worked_example.md)

---

## 1. Overview & Benchmark Sequence

This document provides the exact, canonical cycle-by-cycle hardware trace for the classic WAR/WAW hazard elimination test sequence:

```assembly
Inst 1: ADD.D F2, F4, F6   ; F4 = 4.0, F6 = 2.0 (FP Adder Latency = 2 cycles)
Inst 2: MUL.D F2, F2, F8   ; F8 = 3.0           (FP Multiplier Latency = 6 cycles)
```

### Initial Hardware State (Cycle 0)
- **Register File:** `F4 = 4.00, F6 = 2.00, F8 = 3.00, F2 = 0.00`
- **Register Status Table ($Q_i$):** All entries `TAG_NONE` (0)
- **Reservation Stations:** All `ADD1`..`3` and `MUL1`..`3` are `IDLE` (`busy = false`)
- **CDB Bus:** Inactive

---

## 2. Hazard Mechanics & Elimination Proof

### A. Write-After-Read (WAR / Anti-Dependency) Elimination
- **The Hazard:** Inst 2 (`MUL.D`) uses `F2` as a source operand, while Inst 2 also writes to `F2`. In a naive in-order machine, Inst 2 could overwrite `F2` before Inst 1 reads it, or Inst 2 must stall until Inst 1 completes.
- **Tomasulo Solution:** At Cycle 2 (Issue of Inst 2), `MUL1` latches `Qj = TAG_ADD1` directly from `reg_status[F2].qi`. Inst 2 issues **immediately in Cycle 2 without stalling**! When `ADD1` broadcasts at Cycle 4, `MUL1` captures the value directly off the CDB (`Vj = 6.00`).

### B. Write-After-Write (WAW / Output Dependency) Elimination
- **The Hazard:** Both Inst 1 and Inst 2 write to destination register `F2`. If Inst 1 completed after Inst 2, Inst 1 would corrupt the final value of `F2`.
- **Tomasulo Solution:** At Cycle 2 (Issue of Inst 2), the Register Status Table entry `reg_status[F2].qi` is overwritten with `TAG_MUL1`. When Inst 1 completes at Cycle 4 and broadcasts `(TAG_ADD1, 6.00, F2)` on the CDB, the Register Status Table snoops the broadcast, observes `reg_status[F2].qi == TAG_MUL1` ($\ne \text{TAG\_ADD1}$), and **ignores the register write**. `reg_file[F2]` remains untouched until `MUL1` completes at Cycle 10 with final value `18.00`.

---

## 3. Cycle-by-Cycle Canonical Trace

All phase evaluations follow the strict **reverse pipeline evaluation order**:
$$\text{Phase 1: Write Result (CDB Broadcast)} \longrightarrow \text{Phase 2: Execute} \longrightarrow \text{Phase 3: Issue}$$

---

### CYCLE 1

- **Phase 1 (Write Result / CDB):** Inactive.
- **Phase 2 (Execute):** Inactive.
- **Phase 3 (Issue):**
  - Fetch Inst 1: `ADD.D F2, F4, F6`.
  - Allocate RS: `ADD1` (`busy = true`, `op = ADD_D`, `dest = F2`).
  - Read operands:
    - `reg_status[F4].qi == TAG_NONE` $\rightarrow$ `Vj = 4.0`, `Qj = TAG_NONE`.
    - `reg_status[F6].qi == TAG_NONE` $\rightarrow$ `Vk = 2.0`, `Qk = TAG_NONE`.
  - Rename destination: `reg_status[F2].qi = TAG_ADD1`.
  - RS State: `ADD1` is `RS_STATE_READY` (`cycles_remaining = 2`).

```
[Register Status Table]
  F2 : Qi = TAG_ADD1 (RegFile = 0.00)

[Reservation Stations]
  Tag  | Busy | Op    | Dest | Vj   | Vk   | Qj       | Qk       | Rem | State
  -----+------+-------+------+------+------+----------+----------+-----+-------
  ADD1 | YES  | ADD.D | F2   | 4.0  | 2.0  | TAG_NONE | TAG_NONE | 2   | READY
  MUL1 | NO   | --    | --   | --   | --   | TAG_NONE | TAG_NONE | 0   | IDLE
```

---

### CYCLE 2

- **Phase 1 (Write Result / CDB):** Inactive.
- **Phase 2 (Execute):**
  - `ADD1` enters FP Adder pipeline. Decrements countdown: `cycles_remaining = 2` $\rightarrow$ `1`. State: `RS_STATE_EXEC`.
- **Phase 3 (Issue):**
  - Fetch Inst 2: `MUL.D F2, F2, F8`.
  - Allocate RS: `MUL1` (`busy = true`, `op = MUL_D`, `dest = F2`).
  - Read operands:
    - Source 1 (`F2`): `reg_status[F2].qi == TAG_ADD1` $\rightarrow$ `Qj = TAG_ADD1`, `Vj = --`.
    - Source 2 (`F8`): `reg_status[F8].qi == TAG_NONE` $\rightarrow$ `Vk = 3.0`, `Qk = TAG_NONE`.
  - **WAR Elimination:** Issued without stall!
  - **WAW Elimination:** Rename destination: `reg_status[F2].qi = TAG_MUL1` (overwrites `TAG_ADD1`).
  - RS State: `MUL1` is `RS_STATE_WAIT` (waiting on `Qj == TAG_ADD1`).

```
[Register Status Table]
  F2 : Qi = TAG_MUL1 (RegFile = 0.00)  <-- Renamed to TAG_MUL1!

[Reservation Stations]
  Tag  | Busy | Op    | Dest | Vj   | Vk   | Qj       | Qk       | Rem | State
  -----+------+-------+------+------+------+----------+----------+-----+-------
  ADD1 | YES  | ADD.D | F2   | 4.0  | 2.0  | TAG_NONE | TAG_NONE | 1   | EXEC
  MUL1 | YES  | MUL.D | F2   | --   | 3.0  | TAG_ADD1 | TAG_NONE | 6   | WAIT
```

---

### CYCLE 3

- **Phase 1 (Write Result / CDB):** Inactive.
- **Phase 2 (Execute):**
  - `ADD1` completes 2nd cycle in FP Adder pipeline. Decrements countdown: `cycles_remaining = 1` $\rightarrow$ `0`.
  - `ADD1` computes result: $4.0 + 2.0 = 6.00$. State: `RS_STATE_DONE` (or `WAIT_BROADCAST`).
  - `MUL1` remains in `RS_STATE_WAIT` (`Qj = TAG_ADD1` pending).
- **Phase 3 (Issue):** Issue queue empty.

```
[Reservation Stations]
  Tag  | Busy | Op    | Dest | Vj   | Vk   | Qj       | Qk       | Rem | State
  -----+------+-------+------+------+------+----------+----------+-----+-------
  ADD1 | YES  | ADD.D | F2   | 4.0  | 2.0  | TAG_NONE | TAG_NONE | 0   | DONE
  MUL1 | YES  | MUL.D | F2   | --   | 3.0  | TAG_ADD1 | TAG_NONE | 6   | WAIT
```

---

### CYCLE 4 — KEY CDB FORWARDING & SNOOPING CYCLE

- **Phase 1 (Write Result / CDB):**
  - `ADD1` wins CDB arbitration and broadcasts payload tuple:
    $$\text{CDB Broadcast} \longrightarrow \text{Tag: TAG\_ADD1, Value: 6.00, Dest: F2}$$
  - **CDB Snooping Feedback:**
    1. **`MUL1` Snooping:** `MUL1.Qj == TAG_ADD1` matches! `MUL1` latches `Vj = 6.00` and clears `Qj = TAG_NONE`.
    2. **Register File Snooping (WAW Protection):** RegFile inspects `reg_status[F2].qi`. Since `reg_status[F2].qi == TAG_MUL1` ($\ne \text{TAG\_ADD1}$), **`reg_file[F2]` is NOT updated** with 6.00!
  - `ADD1` clears `busy = false` and resets to `RS_STATE_IDLE`.
- **Phase 2 (Execute):**
  - `MUL1` has both `Qj == TAG_NONE` and `Qk == TAG_NONE`. Dispatches into FP Multiplier pipeline!
  - Decrements countdown: `cycles_remaining = 6` $\rightarrow$ `5`. State: `RS_STATE_EXEC`.
- **Phase 3 (Issue):** Issue queue empty.

```
[Common Data Bus]
  BROADCAST -> Tag: TAG_ADD1, Value: 6.00, Dest: F2

[Register Status Table]
  F2 : Qi = TAG_MUL1 (RegFile = 0.00)  <-- Protected from WAW overwrite!

[Reservation Stations]
  Tag  | Busy | Op    | Dest | Vj   | Vk   | Qj       | Qk       | Rem | State
  -----+------+-------+------+------+------+----------+----------+-----+-------
  ADD1 | NO   | --    | --   | --   | --   | TAG_NONE | TAG_NONE | 0   | IDLE
  MUL1 | YES  | MUL.D | F2   | 6.0  | 3.0  | TAG_NONE | TAG_NONE | 5   | EXEC
```

---

### CYCLES 5 .. 8

- **Phase 1 (Write Result / CDB):** Inactive.
- **Phase 2 (Execute):**
  - `MUL1` executes in 6-cycle FP Multiplier pipeline:
    - **Cycle 5:** `cycles_remaining = 4`
    - **Cycle 6:** `cycles_remaining = 3`
    - **Cycle 7:** `cycles_remaining = 2`
    - **Cycle 8:** `cycles_remaining = 1`
- **Phase 3 (Issue):** Issue queue empty.

---

### CYCLE 9

- **Phase 1 (Write Result / CDB):** Inactive.
- **Phase 2 (Execute):**
  - `MUL1` completes 6th cycle in FP Multiplier pipeline. Decrements countdown: `cycles_remaining = 1` $\rightarrow$ `0`.
  - `MUL1` computes result: $6.00 \times 3.00 = 18.00$. State: `RS_STATE_DONE`.
- **Phase 3 (Issue):** Issue queue empty.

```
[Reservation Stations]
  Tag  | Busy | Op    | Dest | Vj   | Vk   | Qj       | Qk       | Rem | State
  -----+------+-------+------+------+------+----------+----------+-----+-------
  ADD1 | NO   | --    | --   | --   | --   | TAG_NONE | TAG_NONE | 0   | IDLE
  MUL1 | YES  | MUL.D | F2   | 6.0  | 3.0  | TAG_NONE | TAG_NONE | 0   | DONE
```

---

### CYCLE 10 — FINAL WRITEBACK & COMPLETION

- **Phase 1 (Write Result / CDB):**
  - `MUL1` wins CDB arbitration and broadcasts payload tuple:
    $$\text{CDB Broadcast} \longrightarrow \text{Tag: TAG\_MUL1, Value: 18.00, Dest: F2}$$
  - **Register File Update:** RegFile inspects `reg_status[F2].qi`. Since `reg_status[F2].qi == TAG_MUL1`, `reg_file[F2]` updates to `18.00` and `reg_status[F2].qi` clears to `TAG_NONE`.
  - `MUL1` clears `busy = false` and resets to `RS_STATE_IDLE`.
- **Phase 2 (Execute):** All functional units IDLE.
- **Phase 3 (Issue):** Simulation Complete.

```
[Register Status Table]
  All Qi = TAG_NONE (Architectural values valid in RegFile)

[Final Register File State]
  F2 = 18.00 (Expected: (4.0 + 2.0) * 3.0 = 18.00)
  F4 = 4.00, F6 = 2.00, F8 = 3.00
```

---

## 4. Summary Verification Matrix

| Metric / Checkpoint | Expected Behavior | Ground-Truth Verification Result | Pass/Fail |
|:---|:---|:---|:---:|
| **Inst 1 Issue Cycle** | Issues at Cycle 1 to `ADD1` | `ADD1`: `busy=true`, `op=ADD_D`, `Vj=4.0`, `Vk=2.0`, `dest=F2` | **PASS** |
| **Inst 2 Issue Cycle** | Issues at Cycle 2 to `MUL1` without WAR stall | `MUL1`: `busy=true`, `op=MUL_D`, `Qj=TAG_ADD1`, `Vk=3.0`, `dest=F2` | **PASS** |
| **Destination Renaming** | `reg_status[F2].qi` updated to `TAG_MUL1` at Cycle 2 | Prevents WAW overwrite when `ADD1` broadcasts at Cycle 4 | **PASS** |
| **CDB Forwarding** | `ADD1` broadcasts `(TAG_ADD1, 6.00, F2)` at Cycle 4 | `MUL1` captures `Vj=6.00`, clears `Qj`, enters `EXEC` at Cycle 4 | **PASS** |
| **WAW Protection** | `reg_file[F2]` NOT overwritten at Cycle 4 | `reg_file[F2]` remains `0.00` because `Qi == TAG_MUL1` | **PASS** |
| **Execution Duration** | `MUL1` executes Cycles 4..9 (6 cycles) | Completes execution at Cycle 9 (`cycles_remaining = 0`) | **PASS** |
| **Final Writeback** | `MUL1` broadcasts `18.00` at Cycle 10 | `reg_file[F2] = 18.00`, `Qi[F2] = TAG_NONE` at Cycle 10 | **PASS** |
