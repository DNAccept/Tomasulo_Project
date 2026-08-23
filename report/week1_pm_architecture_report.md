# Project Status & Activity Report: Week 1
**Course:** CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design  
**Project:** Project 5: Tomasulo on the Trotro Network  
**Author/Role:** PM & Architecture Lead  
**Date:** August 19, 2026  
**Status:** **GREEN / ON TRACK**

---

## 1. Executive Summary

During Week 1, the primary objective of the PM and Architecture Lead was to establish a rock-solid theoretical foundation, verify the simulator's baseline timing, design the core data structures, and formulate key arbitration policies. By doing so, we have insulated the team from typical down-funnel integration issues (such as race conditions, off-by-one errors, and silent CDB data corruption) prior to entering the implementation phase in Week 2.

All five core architectural tasks and project management gates for Week 1 have been successfully completed:
1. **Reference Trace Verification:** Run and hand-trace validation of `demo_tomasulo.c` showing 100% agreement.
2. **Reservation Station Design:** Pure-struct header (`reservation_station.h`) created and size counts justified in `configs/rs_counts.json`.
3. **Register Status Table Design:** Structural header (`register_status_table.h`) and mathematical logic for WAR/WAW hazard elimination documented.
4. **CDB Arbitration Policy:** Oldest-Issued-Instruction-First policy formulated and tested in a custom collision harness (`test_cdb_simultaneous.c`).
5. **Literature Review:** Paragraph-level citations for the core architecture mapped in `tomasulo_1967_notes.md`.

---

## 2. Technical Deliverables & Activities

### 2.1. Reference Simulator Execution & Hand-Trace Verification
To establish a clear baseline of correct cycle-by-cycle behavior, we compiled and ran the reference simulator [`starter_code/demo_tomasulo.c`](file:///c:/Workspace/tomasulo-trotro-network/starter_code/demo_tomasulo.c), outputting the execution log to [`instructor_demo/demo_tomasulo_trace.log`](file:///c:/Workspace/tomasulo-trotro-network/instructor_demo/demo_tomasulo_trace.log). 

A manual, cycle-by-cycle hand trace was derived for the 4-instruction kernel:
1. `ADD.D F2, F4, F6` (Adder 1, Latency: 2 cycles)
2. `ADD.D F8, F10, F12` (Adder 2, Latency: 2 cycles)
3. `MUL.D F14, F2, F6` (Multiplier 1, Latency: 6 cycles, depends on `F2` from Inst 1)
4. `SUB.D F16, F8, F2` (Adder 1, Latency: 2 cycles, depends on `F8` from Inst 2 and `F2` from Inst 1)

The hand-derived states were matched against the simulator trace in [`instructor_demo/hand_trace_verification.md`](file:///c:/Workspace/tomasulo-trotro-network/instructor_demo/hand_trace_verification.md). 

#### Critical Insights Formulated:
* **Reverse Pipeline Phase Evaluation:** To avoid simulation race conditions, the execution loop is processed in reverse:
  $$\text{Phase 1: Write Result (CDB)} \rightarrow \text{Phase 2: Execute} \rightarrow \text{Phase 3: Issue}$$
  This sequence ensures that a reservation station freed in Phase 1 of cycle $T$ (e.g. `ADD1` broadcasting Inst 1 at Cycle 4) can be instantly allocated to a newly issuing instruction in Phase 3 of the same cycle without structural bubbles.
* **Out-of-Order Proof:** The trace verified that `SUB.D` (Inst 4) completed at **Cycle 7**, while the older `MUL.D` (Inst 3) completed at **Cycle 10**, demonstrating true out-of-order execution.

---

### 2.2. Hardware Structure Design
Rather than jumping straight to implementation, we drafted the exact C structure layouts for the primary hardware components in the simulator.

#### Reservation Station (RS) Structure
The layout in [`student_implementation/src/reservation_station.h`](file:///c:/Workspace/tomasulo-trotro-network/student_implementation/src/reservation_station.h) is modeled to mirror physical hardware registers:
* **`Busy`:** 1-bit active flag.
* **`Op`:** Opcode identifier (ADD, SUB, MUL, DIV).
* **`Vj, Vk`:** Double-precision operand values.
* **`Qj, Qk`:** Producer reservation station tags (points to producing RS; `TAG_NONE` if value is ready).
* **`Tag`:** Unique identifier of the RS itself, broadcast on the CDB when writing results.
* **`inst_id`, `issued_cycle`, `cycles_remaining`:** Metadata registers to support age-based CDB arbitration and pipelining.

#### Register Status Table
The layout in [`student_implementation/src/register_status_table.h`](file:///c:/Workspace/tomasulo-trotro-network/student_implementation/src/register_status_table.h) tracks the status of registers `F0`–`F31` via the `qi` field:
* If `qi == TAG_NONE`, the register file contains the up-to-date architectural value.
* If `qi != TAG_NONE`, the register contains a tag pointing to the in-flight reservation station that will write the register's future value.

#### Sizing Decisions ([`configs/rs_counts.json`](file:///c:/Workspace/tomasulo-trotro-network/configs/rs_counts.json)):
* **Adder/Subtractor Stations:** 3 (`ADD1`, `ADD2`, `ADD3`)
* **Multiplier Stations:** 3 (`MUL1`, `MUL2`, `MUL3`)
* *Justification:* The trotro routing algorithm consists of parallel cost additions interspersed with long-latency traffic multipliers ($Distance \times TrafficCongestion + BaseFare$). Having 3 multiplier stations allows the execution engine to overlap up to 3 multipliers (6-cycle latency each) without blocking the issue queue.

---

### 2.3. Common Data Bus (CDB) Arbitration & Unit Test Harness
A major pitfall in Tomasulo implementations is structural bus collision when multiple functional units finish executing in the same cycle. We defined and implemented a robust arbitration policy in [`student_implementation/src/cdb.h`](file:///c:/Workspace/tomasulo-trotro-network/student_implementation/src/cdb.h):

1. **Primary Rule (Age-Based):** The completing reservation station holding the oldest instruction (earliest `issued_cycle` or lowest `inst_id`) wins the CDB broadcast.
2. **Tie-Breaker:** If issued on the same cycle, Adder stations take priority over Multiplier stations.
3. **Deferred Execution:** The losing station transitions to `RS_STATE_DONE` and holds its result, competing again on cycle $N+1$.

#### Test Verification:
We built a dedicated test harness in [`tests/test_cdb_simultaneous.c`](file:///c:/Workspace/tomasulo-trotro-network/tests/test_cdb_simultaneous.c) to validate this policy. The test forces `MUL1` (6-cycle latency, issued Cycle 1) and `ADD1` (2-cycle latency, issued Cycle 5) to finish simultaneously on Cycle 7.
* **Cycle 8:** `MUL1` (oldest) wins CDB arbitration and broadcasts `12.00` to `F10`.
* **Cycle 9:** `ADD1` wins CDB arbitration and broadcasts `12.00` to `F4`.
* **Assertions Passed:** Single CDB occupancy constraint checked ($B \le 1$ broadcast/cycle); register values correctly matched; no data loss or corruption occurred.

---

### 2.4. Literature Review (Tomasulo 1967)
To ensure defense readiness, we conducted a rigorous reading of Robert Tomasulo's original 1967 IBM Journal paper. Key references were compiled in [`docs/paper_notes/tomasulo_1967_notes.md`](file:///c:/Workspace/tomasulo-trotro-network/docs/paper_notes/tomasulo_1967_notes.md) to support live questioning:
* **Reservation Stations:** Section 2, Page 27, Paragraphs 1-3.
* **Register Renaming (Qi Tagging):** Section 3, Page 28, Paragraphs 2-4.
* **CDB Forwarding:** Section 4, Pages 29-31, Paragraphs 1-6.

---

## 3. Project Management & Compliance Status

* **Team Coordination:** The baseline configs have been seeded with team seed `31505` inside [`configs/team_seed.json`](file:///c:/Workspace/tomasulo-trotro-network/configs/team_seed.json) to ensure reproducible data generation in Week 3.
* **Compliance Logs:** The AI-Use Log has been updated in [`ai_use_declaration/ai_use_log.md`](file:///c:/Workspace/tomasulo-trotro-network/ai_use_declaration/ai_use_log.md) to reflect Gemini assistance in scaffolding the structural definitions and CDB tests.
* **Git Versioning:** Deliverables have been pushed cleanly to the repository `DNAccept/Tomasulo_Project` under commit `279a689`.

---

## 4. Week 1 Deliverables Checklist

| Deliverable | Location | Status |
|---|---|:---:|
| Reference Simulator Trace | [`demo_tomasulo_trace.log`](file:///c:/Workspace/tomasulo-trotro-network/instructor_demo/demo_tomasulo_trace.log) | **Done** |
| Hand-Trace Verification Table | [`hand_trace_verification.md`](file:///c:/Workspace/tomasulo-trotro-network/instructor_demo/hand_trace_verification.md) | **Done** |
| RS Definition Header | [`reservation_station.h`](file:///c:/Workspace/tomasulo-trotro-network/student_implementation/src/reservation_station.h) | **Done** |
| RS Count Config | [`rs_counts.json`](file:///c:/Workspace/tomasulo-trotro-network/configs/rs_counts.json) | **Done** |
| Register Status Header | [`register_status_table.h`](file:///c:/Workspace/tomasulo-trotro-network/student_implementation/src/register_status_table.h) | **Done** |
| CDB Definition & Arbiter | [`cdb.h`](file:///c:/Workspace/tomasulo-trotro-network/student_implementation/src/cdb.h) | **Done** |
| Simultaneous CDB Unit Test | [`test_cdb_simultaneous.c`](file:///c:/Workspace/tomasulo-trotro-network/tests/test_cdb_simultaneous.c) | **Done** |
| Tomasulo 1967 Paper Notes | [`tomasulo_1967_notes.md`](file:///c:/Workspace/tomasulo-trotro-network/docs/paper_notes/tomasulo_1967_notes.md) | **Done** |
| Weekly Summary & Defence Guide | [`week1_summary_and_defence_guide.md`](file:///c:/Workspace/tomasulo-trotro-network/docs/week1_summary_and_defence_guide.md) | **Done** |
| AI-Use Log | [`ai_use_log.md`](file:///c:/Workspace/tomasulo-trotro-network/ai_use_declaration/ai_use_log.md) | **Done** |

---

## 5. Forward Planning: Week 2 Transition

With the mathematical models and structural interfaces verified, the team will transition to **Week 2: Core Execution Engine Implementation**. The main targets are:
1. Implementation of the core simulation loop in `tomasulo_sim.c` (integrating the headers built in Week 1).
2. Implementing issue, execute, and write-result transition logic.
3. Hooking up the test suite to verify pipeline step latency correctness.
