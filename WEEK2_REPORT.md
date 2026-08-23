# Week 2 Milestone Report — Tomasulo Algorithm Engine & WAR/WAW Elimination

**Course:** CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design  
**Project:** Project 5: Tomasulo on the Trotro Network  
**Milestone:** Week 2 — Full Reservation-Station, Register-Status-Table & CDB Engine  
**Repository:** [`Tomasulo_Project`](https://github.com/DNAccept/Tomasulo_Project.git)

---

## 1. Executive Summary & Deliverables

During Week 2, we built the complete cycle-accurate C implementation of Tomasulo's dynamic scheduling algorithm, extending beyond Week 1's preliminary demo.

```
+--------------------------------------------------------------------------------------------------+
|                                    WEEK 2 DELIVERABLES SUMMARY                                    |
+--------------------------------------------------------------------------------------------------+
| 1. Full C Simulator Engine          -> student_implementation/src/tomasulo_sim.c                 |
|                                     -> student_implementation/src/tomasulo_sim.h                 |
| 2. Hardware Structure Headers       -> student_implementation/src/reservation_station.h          |
|                                     -> student_implementation/src/register_status_table.h        |
|                                     -> student_implementation/src/cdb.h                          |
| 3. Starter Code Scaffold with TODOs -> starter_code/starter_tomasulo.c                           |
| 4. Automated Unit Test Harness      -> tests/test_war_waw.c                                      |
| 5. Validation & Trace Evidence      -> WEEK2_REPORT.md                                           |
+--------------------------------------------------------------------------------------------------+
```

---

## 2. Architectural Design & Implementation ("The WHY")

### A. Reservation Station Data Structure ([`reservation_station.h`](file:///c:/Workspace/tomasulo-trotro-network/student_implementation/src/reservation_station.h))
We implemented two decoupled reservation station pools (3 stations per functional unit type, configured per `configs/rs_counts.json`):
- **Adder/Subtractor Pool:** `ADD1`, `ADD2`, `ADD3` (Latency: `ADD.D`=2, `SUB.D`=2)
- **Multiplier/Divider Pool:** `MUL1`, `MUL2`, `MUL3` (Latency: `MUL.D`=6, `DIV.D`=10)

Each station holds:
- `busy` (`bool`): Active in-flight allocation flag.
- `op` (`OpType`): Arithmetic operation opcode.
- `Vj`, `Vk` (`double`): Latch registers holding resolved source operand values.
- `Qj`, `Qk` (`Tag`): Source producer tags (`TAG_NONE` if value is valid in `Vj`/`Vk`).
- `tag` (`Tag`): Unique hardware identifier broadcast on the CDB upon completion.
- `cycles_remaining` (`int`): Down-counter for functional unit execution pipeline.
- `state` (`RSState`): Explicit tracking (`IDLE`, `WAIT`, `READY`, `EXEC`, `DONE`).

### B. Register Status Table & WAR/WAW Elimination ([`register_status_table.h`](file:///c:/Workspace/tomasulo-trotro-network/student_implementation/src/register_status_table.h))
We maintain a 32-entry architectural register status table (`F0`–`F31`). Each entry holds `Qi` (the `Tag` of the reservation station actively computing its future value, or `TAG_NONE` if the register file holds the valid value).

```
========================================================================================
HOW DYNAMIC RENAMING ELIMINATES WAR & WAW HAZARDS:
========================================================================================
1. Write-After-Read (WAR / Anti-dependency):
   Inst 1: ADD.D F2, F4, F6
   Inst 2: MUL.D F2, F2, F8   <-- Reuses F2 as both source and destination!

   In an in-order machine, Inst 2 writing to F2 would overwrite F2 before Inst 1 finishes reading.
   In Tomasulo:
   - At Cycle 2 (Issue of Inst 2), Inst 2 copies F2's current state (Tag ADD1) into MUL1.Qj.
   - Inst 2 renames destination F2: reg_status[F2].qi = MUL1.
   - Inst 2 is dispatched into MUL1 without stalling!

2. Write-After-Write (WAW / Output dependency):
   - At Cycle 4, Inst 1 (ADD.D) completes and broadcasts (ADD1, 6.00) on the CDB.
   - CDB Snooping checks reg_status[F2].qi. Because Inst 2 issued at Cycle 2,
     reg_status[F2].qi == MUL1 (NOT ADD1).
   - Therefore, the register file for F2 is NOT overwritten with 6.00!
   - Inst 1's result forwards directly into MUL1.Vj and clears MUL1.Qj without
     corrupting the architectural destination register.
   - At Cycle 10, Inst 2 broadcasts (MUL1, 18.00). reg_status[F2].qi matches MUL1,
     updating reg_file[F2] to 18.00 and clearing Qi to TAG_NONE.
========================================================================================
```

### C. Reverse-Pipeline Cycle Evaluation Order
Within every clock cycle, the engine executes in reverse order:
1. **`tomasulo_step_write_result()` (Phase 1):** Completing functional units broadcast `(Tag, Value)` on the CDB. Waiting reservation stations latch operands (`Vj`/`Vk`), and matching register status entries update. The broadcasting RS is freed.
2. **`tomasulo_step_execute()` (Phase 2):** Stations with `Qj == TAG_NONE && Qk == TAG_NONE` begin or decrement functional unit execution.
3. **`tomasulo_step_issue()` (Phase 3):** Fetches next instruction from PC, allocates a free RS (including stations freed in Phase 1 of the same cycle), reads operands / tags, and updates the register status table.

---

## 3. Hard Requirement: WAR/WAW Test Case & Trace Evidence

### Test Sequence
```assembly
Inst 1: ADD.D F2, F4, F6   # F4 = 4.0, F6 = 2.0 (Latency: 2 cycles)
Inst 2: MUL.D F2, F2, F8   # F8 = 3.0           (Latency: 6 cycles)
```
- **Initial Register File:** `F4 = 4.00, F6 = 2.00, F8 = 3.00, F2 = 0.00`
- **Expected Final Register State:** `F2 = (4.0 + 2.0) * 3.0 = 18.00`

### Complete Cycle-by-Cycle Simulator Trace

```
========================================================================================
                                     CYCLE  1
========================================================================================

[Instruction Status]
ID   | Instruction              | Issue  | Exec Complete  | Write Result
-----+--------------------------+--------+---------------+-------------
1    | ADD.D F2, F4, F6         | 1      | --             | --          
2    | MUL.D F2, F2, F8         | --     | --             | --          

[Reservation Stations (3 Add/Sub, 3 Mul/Div)]
Tag   | Busy | Op    | Vj      | Vk      | Qj    | Qk    | Rem   | State   
------+------+-------+---------+---------+-------+-------+-------+----------
ADD1  | YES  | ADD.D | 4.0     | 2.0     |  --   |  --   | 2     | READY   
ADD2  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
ADD3  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL1  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL2  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL3  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    

[Common Data Bus (CDB)]
INACTIVE (No broadcast this cycle)

[Register Status (Pending Producers)]
F2 : Qi = ADD1  (Current RegFile Value = 0.00)

========================================================================================
                                     CYCLE  2
========================================================================================

[Instruction Status]
ID   | Instruction              | Issue  | Exec Complete  | Write Result
-----+--------------------------+--------+---------------+-------------
1    | ADD.D F2, F4, F6         | 1      | 2..exec        | --          
2    | MUL.D F2, F2, F8         | 2      | --             | --          

[Reservation Stations (3 Add/Sub, 3 Mul/Div)]
Tag   | Busy | Op    | Vj      | Vk      | Qj    | Qk    | Rem   | State   
------+------+-------+---------+---------+-------+-------+-------+----------
ADD1  | YES  | ADD.D | 4.0     | 2.0     |  --   |  --   | 1     | EXEC    
ADD2  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
ADD3  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL1  | YES  | MUL.D | --      | 3.0     | ADD1  |  --   | 6     | WAIT    
MUL2  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL3  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    

[Common Data Bus (CDB)]
INACTIVE (No broadcast this cycle)

[Register Status (Pending Producers)]
F2 : Qi = MUL1  (Current RegFile Value = 0.00)

========================================================================================
                                     CYCLE  3
========================================================================================

[Instruction Status]
ID   | Instruction              | Issue  | Exec Complete  | Write Result
-----+--------------------------+--------+---------------+-------------
1    | ADD.D F2, F4, F6         | 1      | 2..3           | --          
2    | MUL.D F2, F2, F8         | 2      | --             | --          

[Reservation Stations (3 Add/Sub, 3 Mul/Div)]
Tag   | Busy | Op    | Vj      | Vk      | Qj    | Qk    | Rem   | State   
------+------+-------+---------+---------+-------+-------+-------+----------
ADD1  | YES  | ADD.D | 4.0     | 2.0     |  --   |  --   | 0     | DONE    
ADD2  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
ADD3  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL1  | YES  | MUL.D | --      | 3.0     | ADD1  |  --   | 6     | WAIT    
MUL2  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL3  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    

[Common Data Bus (CDB)]
INACTIVE (No broadcast this cycle)

[Register Status (Pending Producers)]
F2 : Qi = MUL1  (Current RegFile Value = 0.00)

========================================================================================
                                     CYCLE  4
========================================================================================

[Instruction Status]
ID   | Instruction              | Issue  | Exec Complete  | Write Result
-----+--------------------------+--------+---------------+-------------
1    | ADD.D F2, F4, F6         | 1      | 2..3           | 4           
2    | MUL.D F2, F2, F8         | 2      | 4..exec        | --          

[Reservation Stations (3 Add/Sub, 3 Mul/Div)]
Tag   | Busy | Op    | Vj      | Vk      | Qj    | Qk    | Rem   | State   
------+------+-------+---------+---------+-------+-------+-------+----------
ADD1  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
ADD2  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
ADD3  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL1  | YES  | MUL.D | 6.0     | 3.0     |  --   |  --   | 5     | EXEC    
MUL2  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL3  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    

[Common Data Bus (CDB)]
BROADCAST -> Producer: ADD1, Value: 6.00 (Inst #1)

[Register Status (Pending Producers)]
F2 : Qi = MUL1  (Current RegFile Value = 0.00)

========================================================================================
                                     CYCLE  5..8
========================================================================================
MUL1 actively executes in Multiplier Functional Unit pipeline (Cycles remaining: 4 -> 3 -> 2 -> 1).

========================================================================================
                                     CYCLE  9
========================================================================================

[Instruction Status]
ID   | Instruction              | Issue  | Exec Complete  | Write Result
-----+--------------------------+--------+---------------+-------------
1    | ADD.D F2, F4, F6         | 1      | 2..3           | 4           
2    | MUL.D F2, F2, F8         | 2      | 4..9           | --          

[Reservation Stations (3 Add/Sub, 3 Mul/Div)]
Tag   | Busy | Op    | Vj      | Vk      | Qj    | Qk    | Rem   | State   
------+------+-------+---------+---------+-------+-------+-------+----------
ADD1  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL1  | YES  | MUL.D | 6.0     | 3.0     |  --   |  --   | 0     | DONE    

[Common Data Bus (CDB)]
INACTIVE (No broadcast this cycle)

[Register Status (Pending Producers)]
F2 : Qi = MUL1  (Current RegFile Value = 0.00)

========================================================================================
                                     CYCLE 10
========================================================================================

[Instruction Status]
ID   | Instruction              | Issue  | Exec Complete  | Write Result
-----+--------------------------+--------+---------------+-------------
1    | ADD.D F2, F4, F6         | 1      | 2..3           | 4           
2    | MUL.D F2, F2, F8         | 2      | 4..9           | 10          

[Reservation Stations (3 Add/Sub, 3 Mul/Div)]
Tag   | Busy | Op    | Vj      | Vk      | Qj    | Qk    | Rem   | State   
------+------+-------+---------+---------+-------+-------+-------+----------
ADD1  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    
MUL1  | NO   | --    | --      | --      |  --   |  --   | 0     | IDLE    

[Common Data Bus (CDB)]
BROADCAST -> Producer: MUL1, Value: 18.00 (Inst #2)

[Register Status (Pending Producers)]
All architectural registers are resolved and valid in Register File.

========================================================================================
                              SIMULATION COMPLETE AT CYCLE 10                           
========================================================================================

Final Instruction Summary Table:
ID   | Instruction              | Issue  | Exec Range     | Write Result
-----+--------------------------+--------+---------------+-------------
1    | ADD.D F2, F4, F6         | 1      |  2 ..  3        | 4           
2    | MUL.D F2, F2, F8         | 2      |  4 ..  9        | 10          

Final Register State:
  F2 = 18.00 (Expected: 18.00)
```

---

## 4. Hand-Trace vs. Simulator Trace Verification

| Cycle | Hand-Derived Hardware State | Simulator Hardware State | Match? |
|:---:|:---|:---|:---:|
| **1** | Inst 1 (`ADD.D`) issues to `ADD1`. `Vj=4.0, Vk=2.0`. `Qi[F2]=ADD1`. | `ADD1`: Busy, `Vj=4.0, Vk=2.0`, `State=READY`. `Qi[F2]=ADD1`. | **YES** |
| **2** | Inst 1 starts execution. Inst 2 (`MUL.D`) issues to `MUL1`. `Qj=ADD1, Vk=3.0`. `Qi[F2]=MUL1`. | `ADD1`: `EXEC` (Rem=1). `MUL1`: `WAIT` (`Qj=ADD1, Vk=3.0`). `Qi[F2]=MUL1`. | **YES** |
| **3** | Inst 1 finishes execution (`Rem=0`). `MUL1` waits for `ADD1`. | `ADD1`: `DONE` (Rem=0). `MUL1`: `WAIT`. | **YES** |
| **4** | **Inst 1 broadcasts `6.00` on CDB.** `MUL1` captures `Vj=6.00, Qj=TAG_NONE`. `Qi[F2]` remains `MUL1` (WAW protected). `MUL1` starts `EXEC`. `ADD1` freed. | **CDB: `ADD1 -> 6.00`**. `MUL1`: `EXEC` (Rem=5, `Vj=6.0, Vk=3.0`). `Qi[F2]=MUL1`. `ADD1`: `IDLE`. | **YES** |
| **5..8** | `MUL1` executes in Multiplier functional unit (Cycles 5, 6, 7, 8). | `MUL1`: `EXEC` (Rem countdown: 4 -> 3 -> 2 -> 1). | **YES** |
| **9** | `MUL1` completes execution (`Rem=0`). | `MUL1`: `DONE` (Rem=0). | **YES** |
| **10** | **Inst 2 broadcasts `18.00` on CDB.** `Qi[F2]==MUL1` matches -> `reg_file[F2]=18.00`, `Qi[F2]=TAG_NONE`. `MUL1` freed. | **CDB: `MUL1 -> 18.00`**. `reg_file[F2]=18.00`, `Qi[F2]=TAG_NONE`. All `IDLE`. | **YES** |

---

## 5. Automated Unit Test Results ([`tests/test_war_waw.c`](file:///c:/Workspace/tomasulo-trotro-network/tests/test_war_waw.c))

The automated test runner was compiled with `-Wall -Wextra -Werror` and executed:
```bash
gcc -Wall -Wextra -Werror -DTOMASULO_TEST_RUNNER -o test_war_waw.exe tests/test_war_waw.c student_implementation/src/tomasulo_sim.c
./test_war_waw.exe
```

**Output:**
```
====================================================================
     RUNNING AUTOMATED TEST: WAR & WAW HAZARD ELIMINATION           
====================================================================
[ASSERT @ Cycle 2] Inst 2 issued into MUL1 with Qj=ADD1, destination renamed to MUL1.
[ASSERT @ Cycle 4 - Phase 1] Checking CDB broadcast and snooping...
  -> PASS: MUL1 captured Vj=6.0, Qj cleared, F2 status remained TAG_MUL1 (WAW preserved).
[ASSERT @ Cycle 10 - Phase 1] Checking CDB broadcast from MUL1...
  -> PASS: MUL1 broadcast 18.00, reg_file[F2] correctly updated to 18.00.

[FINAL POST-SIMULATION VERIFICATION]
  1. Checking issue timing: Inst 2 Issue (2) < Inst 1 Write Result (4)... PASS
  2. Checking pipeline timing: ADD.D (Issue 1, Exec 2..3, Write 4)... PASS
  3. Checking pipeline timing: MUL.D (Issue 2, Exec 4..9, Write 10)... PASS
  4. Checking numerical correctness: F2 = 18.00 (expected 18.00)... PASS

====================================================================
   >>> ALL WEEK 2 WAR/WAW AUTOMATED TESTS PASSED SUCCESSFULLY! <<<  
====================================================================
```

---

## 6. Known Limitations & Week 3 Scope

Per project constraints, the following features are intentionally scheduled for **Week 3**:
1. **Arbitration for Arbitrary Simultaneous CDB Collisions:** Week 2 simulator uses primary age-based arbitration; Week 3 will integrate the fully generalized dynamic arbiter across multi-instruction traces.
2. **Full Trotro Route-Cost Optimization Benchmark Generation:** `student_implementation/gen_tomasulo_kernel.py` reading from `configs/team_seed.json` to generate long kernel traces in `datasets/`.
3. **Comprehensive IPC & Sensitivity Benchmarking:** Running comparative in-order vs. out-of-order execution across variable RS sizing and latencies.
