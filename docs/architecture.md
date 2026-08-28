# Tomasulo Microarchitecture Design Document

**Course:** CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design  
**Project:** Project 5 — Tomasulo on the Trotro Network  
**Repository:** [`Tomasulo_Project`](https://github.com/DNAccept/Tomasulo_Project.git)

---

## 1. Overview & Architectural Principles

This document defines the microarchitectural specification for the cycle-accurate Tomasulo algorithm engine applied to dynamic floating-point route-cost optimisation kernels.

The engine implements dynamic out-of-order execution using **Reservation Stations (RS)** for hazard handling and instruction buffering, a **Register Status Table ($Q_i$)** for tag-based register renaming, and a single-channel **Common Data Bus (CDB)** for result forwarding and hazard elimination (WAR & WAW).

---

## 2. Hardware Data Structures & Fields

### 2.1. Reservation Station Structure (`ReservationStation`)

Each reservation station entry acts as a dynamic instruction buffer and operand snoop node. The struct comprises the following fields:

| Field Name | Type | Description |
|:---|:---|:---|
| `busy` | `bool` | **Allocation Bit:** `true` if station holds an active in-flight instruction; `false` if idle. |
| `op` | `OpType` | **Opcode:** Operation identifier (`OP_ADD_D`, `OP_SUB_D`, `OP_MUL_D`, `OP_DIV_D`). |
| `tag` | `Tag` | **Station Tag:** Unique hardware tag identifier (`TAG_ADD1`..`3`, `TAG_MUL1`..`3`). |
| `dest` | `int` | **Destination Register:** Architectural register index (`F0`–`F31`) receiving the result. |
| `Vj` | `double` | **Operand 1 Value:** Resolved floating-point value for Source 1 (valid if `Qj == TAG_NONE`). |
| `Vk` | `double` | **Operand 2 Value:** Resolved floating-point value for Source 2 (valid if `Qk == TAG_NONE`). |
| `Qj` | `Tag` | **Operand 1 Producer Tag:** Tag of producing RS for Source 1 (`TAG_NONE` if ready). |
| `Qk` | `Tag` | **Operand 2 Producer Tag:** Tag of producing RS for Source 2 (`TAG_NONE` if ready). |

```c
typedef struct {
    Tag tag;                    /* Station unique identifier (TAG_ADD1..3, TAG_MUL1..3) */
    bool busy;                  /* 1 bit: Allocation flag */
    OpType op;                  /* Operation code (ADD.D, SUB.D, MUL.D, DIV.D) */
    int dest;                   /* Target architectural destination register (0..31) */
    
    double vj;                  /* Source 1 Value (valid when qj == TAG_NONE) */
    double vk;                  /* Source 2 Value (valid when qk == TAG_NONE) */
    
    Tag qj;                     /* Source 1 Producer Tag (TAG_NONE if ready) */
    Tag qk;                     /* Source 2 Producer Tag (TAG_NONE if ready) */
    
    /* Execution countdown & CDB buffer state */
    int cycles_remaining;       /* Countdown timer for functional unit execution */
    double computed_result;     /* Result buffer waiting for CDB broadcast */
    RSState state;              /* IDLE, WAIT, READY, EXEC, DONE, WAIT_BROADCAST */
} ReservationStation;
```

---

### 2.2. Register Status Table ($Q_i$) & Architectural Register File

The Register Status Table tracks pending producer tags across all 32 double-precision floating-point registers (`F0`–`F31`).

- **Entry Representation:** Each register `F[i]` holds a `Tag qi`.
- **`qi == TAG_NONE` (0):** The register file contains the up-to-date, valid architectural value.
- **`qi == TAG_RS` ($\ne 0$):** An in-flight instruction dispatched to reservation station `TAG_RS` will produce the future value for `F[i]`.
- **WAR/WAW Elimination Mechanism:**
  - **WAR:** Source operands are copied into `Vj`/`Vk` (or `Qj`/`Qk`) during the **Issue** phase. Subsequent instructions issuing to the same destination register update `qi` without corrupting older in-flight reads.
  - **WAW:** When an instruction completes and broadcasts on the CDB, `reg_status[dest].qi` is updated **only if** `reg_status[dest].qi == broadcasting_tag`. If a newer instruction has re-tagged `dest`, the stale update is ignored.

---

## 3. Functional Units & Pipeline Latency Specifications

The core microarchitecture features two distinct functional unit pools:

```
+-----------------------------------------------------------------------------------+
| FUNCTIONAL UNIT POOL  | RS TAGS         | COUNT | PIPELINE LATENCY | OPCODES      |
+-----------------------+-----------------+-------+------------------+--------------+
| FP Adder / Subtractor | ADD1, ADD2, ADD3| 3 RS  | 2 Cycles         | ADD.D, SUB.D |
| FP Multiplier / Div   | MUL1, MUL2, MUL3| 3 RS  | 6 Cycles (MUL)   | MUL.D, DIV.D |
+-----------------------------------------------------------------------------------+
```

- **Adder Pipeline (2 Cycles):**
  - Cycle 1: Exponent match & mantissa alignment.
  - Cycle 2: Mantissa addition/subtraction & normalization $\rightarrow$ Result ready.
- **Multiplier Pipeline (6 Cycles):**
  - Cycles 1–5: Iterative partial product reduction.
  - Cycle 6: Final accumulation & rounding $\rightarrow$ Result ready.

---

## 4. Common Data Bus (CDB) & Arbitration Specification

### 4.1. Single-CDB Baseline Constraint
- The baseline microarchitecture features **1 Common Data Bus (CDB)** capable of driving **at most 1 broadcast per clock cycle** (`(Tag, Value, Dest)` tuple).

### 4.2. Arbitration Rule for Simultaneous FU Completions

> [!IMPORTANT]  
> **Arbitration Policy: Fixed Priority by Lower Reservation Station Tag Index**  
> When multiple functional units finish execution in the exact same clock cycle $N$, access to the single CDB is granted using a fixed priority order based on reservation station index:
>
> $$\text{Priority Order: } \text{TAG\_ADD1} > \text{TAG\_ADD2} > \text{TAG\_ADD3} > \text{TAG\_MUL1} > \text{TAG\_MUL2} > \text{TAG\_MUL3}$$

#### Detailed Step-by-Step Arbitration Logic:
1. **Completion Detection (Phase 2 - Execute):** At cycle $N$, all stations in `RS_STATE_EXEC` with `cycles_remaining == 0` complete computation and move to `RS_STATE_WAIT_BROADCAST`.
2. **Priority Evaluation (Phase 1 - Write Result):** The arbiter selects the competing station with the **lowest numerical Tag value** (highest priority).
3. **Winner Actions (Cycle $N$):**
   - Drives CDB with `(tag, computed_result, dest)`.
   - All snooping RS entries matching `Qj == tag` latch `Vj = computed_result` and set `Qj = TAG_NONE`.
   - All snooping RS entries matching `Qk == tag` latch `Vk = computed_result` and set `Qk = TAG_NONE`.
   - If `reg_status[dest].qi == tag`, `reg_file[dest] = computed_result` and `reg_status[dest].qi = TAG_NONE`.
   - Winner reservation station clears `busy = false` and resets to `RS_STATE_IDLE`.
4. **Loser Actions (Cycle $N$ Stalling & Rebroadcast):**
   - The losing reservation station(s) **stall for 1 cycle**, holding `busy = true`, `state = RS_STATE_WAIT_BROADCAST`, and retaining `computed_result`.
   - The losing station re-enters arbitration on cycle $N+1$ and rebroadcasts as soon as higher-priority contenders clear.

---

## 5. Summary Table of Microarchitectural State Transitions

```
[ISSUE] ──> Allocates free RS, reads RegFile/Qi, sets Qj/Qk or Vj/Vk, sets Qi[dest] = Tag
   │
   ▼
[WAIT] ───> Snoops CDB for matching Qj/Qk tags to capture Vj/Vk
   │
   ▼
[READY] ──> Both Qj == TAG_NONE and Qk == TAG_NONE; dispatches to FU
   │
   ▼
[EXEC] ───> Decrements cycles_remaining (Adder: 2 cycles, Multiplier: 6 cycles)
   │
   ▼
[DONE / WAIT_BROADCAST] ──> Computes result; enters CDB Arbitration
   │
   ├─► Winner ──> Broadcasts on CDB, updates snooping RS & RegFile/Qi, frees RS to IDLE
   └─► Loser ───> Stalls 1 cycle in WAIT_BROADCAST, re-arbitrates on next cycle
```
