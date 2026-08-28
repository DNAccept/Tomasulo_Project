/* =====================================================================
 * starter_tomasulo.c
 *
 * PROJECT 5 — Tomasulo on the Trotro Network
 * (C/C++ Implementation Lead — single evolving project file)
 *
 * WEEK 2 deliverable (DONE):
 *   "Implement reservation stations and register-status table in
 *    starter_tomasulo.c; implement the issue() function."
 *
 * WEEK 3 deliverable (DONE):
 *   "Implement CDB broadcast and functional-unit latencies (ADD=2,
 *    MUL=6); implement execute() and write-result()."
 *
 * WEEK 4 deliverable (DONE) -- Level-3 extension: SECOND CDB
 *   "Finish chosen Level-3 extension (2nd CDB, or load/store
 *    reservation station); live code-modification readiness."
 *
 * Status of the three-phase pipeline in THIS file:
 *   issue()        -> DONE (Week 2)
 *   execute()      -> DONE (Week 3)
 *   write_result() -> DONE (Week 3), EXTENDED (Week 4: supports up to
 *                     `active_cdb_count` simultaneous broadcasts)
 *
 * Data structures (Week 2, Part II §H "Architecture & Design Tasks"):
 *   - Reservation station: busy bit, op, Qj/Qk (source tags or ready
 *     values), unique tag identifying this station as a producer.
 *   - Register-status table: architectural register -> producing RS
 *     tag (or -1 if the register file already holds the current
 *     value).
 *
 * WEEK 2 CRITICAL GATE (Testing/Validation Lead sign-off required
 * before proceeding to Week 3): the hand-traced WAR/WAW example
 *     ADD.D F2,F4,F6  ->  MUL.D F2,F2,F8
 * must issue with the correct tags. See validate_war_waw_example()
 * below -- this still runs first in main() every time, so the gate
 * is re-verified on every run.
 *
 * CDB ARBITRATION POLICY (Week 3, extended Week 4):
 *   In any cycle, at most `active_cdb_count` reservation stations may
 *   broadcast (1 for the Week 3 baseline, 2 once the Week 4 extension
 *   is enabled). When MORE stations are ready than there are CDBs
 *   available in that cycle, the extras are DEFERRED (left with
 *   result_ready still set) and re-considered on the next cycle, in
 *   the same fixed-priority order:
 *     1. Lower-latency functional-unit class first (Adder before
 *        Multiplier).
 *     2. Within a class, lowest reservation-station index first
 *        (oldest slot / program-order tie-break proxy).
 *   A deferred station does NOT re-execute -- its result is already
 *   computed and simply waits its turn for a free CDB slot.
 *
 * WEEK 4 EXTENSION -- SECOND CDB:
 *   `active_cdb_count` is a runtime variable (not a #define) so the
 *   SAME simulator binary can run the identical kernel once with 1
 *   CDB and once with 2 CDBs, letting main() print a direct cycle-
 *   count / IPC comparison -- required evidence for the Week 4
 *   "measurable speedup" deliverable. The sample kernel below is
 *   deliberately built so THREE reservation stations become ready in
 *   the very same cycle: with 1 CDB this forces two full cycles of
 *   deferral; with 2 CDBs, only one station is deferred by a single
 *   cycle. Both behaviours are visible in the printed trace.
 *
 * Build:   gcc -Wall -Wextra -std=c11 -o starter_tomasulo starter_tomasulo.c
 * Run:     ./starter_tomasulo
 * ===================================================================== */

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdbool.h>
#include <assert.h>

/* ---------------------------------------------------------------------
 * Configuration (extend as your team's seed dictates)
 * ------------------------------------------------------------------- */
#define NUM_ADD_RS   3      /* reservation stations for the Adder      */
#define NUM_MUL_RS   2      /* reservation stations for the Multiplier */
#define NUM_REGS     32     /* F0..F31                                 */
#define MAX_INSTR    64     /* room for the full seeded kernel         */

#define ADD_LATENCY  2       /* per project brief */
#define MUL_LATENCY  6       /* per project brief */

#define MAX_CDB      2       /* Week 4: hardware supports up to 2 CDBs */

/* Week 4: number of CDBs actually active THIS run (1 = Week 3
 * baseline, 2 = Week 4 extension). Runtime, not a #define, so main()
 * can run the same kernel both ways for a direct comparison. */
static int active_cdb_count = 1;

typedef enum { OP_ADDD, OP_MULD, OP_SUBD, OP_DIVD } OpType;

static const char *op_name(OpType op) {
    switch (op) {
        case OP_ADDD: return "ADD.D";
        case OP_MULD: return "MUL.D";
        case OP_SUBD: return "SUB.D";
        case OP_DIVD: return "DIV.D";
    }
    return "?";
}

/* ---------------------------------------------------------------------
 * Instruction (static program / loaded kernel)
 * ------------------------------------------------------------------- */
typedef struct {
    OpType op;
    int    dest;
    int    src1;
    int    src2;
} Instruction;

static Instruction program[MAX_INSTR];
static int program_len = 0;
static int next_to_issue = 0;

/* ---------------------------------------------------------------------
 * Reservation station
 * ------------------------------------------------------------------- */
typedef struct {
    bool   busy;
    OpType op;
    double Vj, Vk;   /* operand values, once known                    */
    int    Qj, Qk;   /* producing RS tag, or -1 if value already known */
    int    dest;     /* destination architectural register            */
    int    tag;      /* this station's own identity                   */
    int    instr_index;

    /* --- fields used starting Week 3 (execute / write-result) --- */
    bool   executing;
    int    timer;
    bool   result_ready;
    double result;
} ReservationStation;

static ReservationStation add_rs[NUM_ADD_RS];
static ReservationStation mul_rs[NUM_MUL_RS];

/* ---------------------------------------------------------------------
 * Register-status table
 *   reg_status[r] == -1   -> register file holds the current value
 *   reg_status[r] == tag  -> reservation station <tag> will produce
 *                            the next value for register r
 * ------------------------------------------------------------------- */
static int    reg_status[NUM_REGS];
static double reg_file[NUM_REGS];

static int tag_of_add_rs(int i) { return i; }
static int tag_of_mul_rs(int i) { return NUM_ADD_RS + i; }
static void load_kernel(void); /* forward declaration; defined below */

/* ---------------------------------------------------------------------
 * init_state()
 * ------------------------------------------------------------------- */
static void init_state(void) {
    for (int i = 0; i < NUM_REGS; i++) {
        reg_status[i] = -1;
        reg_file[i]   = 0.0;
    }
    for (int i = 0; i < NUM_ADD_RS; i++) memset(&add_rs[i], 0, sizeof(add_rs[i]));
    for (int i = 0; i < NUM_MUL_RS; i++) memset(&mul_rs[i], 0, sizeof(mul_rs[i]));
    next_to_issue = 0;
}

/* ---------------------------------------------------------------------
 * PYTHON INTEGRATION (Python/MATLAB Data & Analysis Lead)
 *
 * Kernel input:  load_kernel_from_file() reads a plain CSV emitted by
 *   gen_tomasulo_kernel.py, one instruction per line:
 *       op,dest,src1,src2
 *   where op is one of ADD.D, SUB.D, MUL.D, DIV.D (case-insensitive)
 *   and dest/src1/src2 are integer register indices (0..31). Blank
 *   lines and lines starting with '#' are ignored. Falls back to the
 *   hand-built demo kernel if the file can't be opened, so this file
 *   still runs standalone before the seed is available.
 *
 * Trace output: if TRACE_CSV_PATH is defined (see run_kernel()), every
 *   cycle appends one row: cycle,event,tag,op,dest,value,add_busy,
 *   mul_busy,ipc_so_far -- exactly the columns analyze_tomasulo_trace.py
 *   needs for IPC-over-time and reservation-station occupancy plots.
 * ------------------------------------------------------------------- */
static FILE *trace_csv = NULL;

static void trace_log(int cycle, const char *event, int tag,
                       const char *op, int dest, double value) {
    if (!trace_csv) return;
    int add_busy = 0, mul_busy = 0;
    for (int i = 0; i < NUM_ADD_RS; i++) if (add_rs[i].busy) add_busy++;
    for (int i = 0; i < NUM_MUL_RS; i++) if (mul_rs[i].busy) mul_busy++;
    double ipc_so_far = cycle > 0 ? (double)next_to_issue / cycle : 0.0;
    fprintf(trace_csv, "%d,%s,%d,%s,%d,%.4f,%d,%d,%.4f\n",
            cycle, event, tag, op ? op : "", dest, value,
            add_busy, mul_busy, ipc_so_far);
}

static OpType parse_op(const char *s) {
    if (!strcasecmp(s, "ADD.D") || !strcasecmp(s, "ADDD")) return OP_ADDD;
    if (!strcasecmp(s, "SUB.D") || !strcasecmp(s, "SUBD")) return OP_SUBD;
    if (!strcasecmp(s, "MUL.D") || !strcasecmp(s, "MULD")) return OP_MULD;
    if (!strcasecmp(s, "DIV.D") || !strcasecmp(s, "DIVD")) return OP_DIVD;
    return OP_ADDD; /* default; malformed rows just become ADD.D */
}

/* Returns true if the file was found and at least one instruction was
 * loaded from it; false means the caller should fall back. */
static bool load_kernel_from_file(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return false;

    program_len = 0;
    char line[256];
    while (fgets(line, sizeof(line), f) && program_len < MAX_INSTR) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        char opstr[16];
        int dest, s1, s2;
        if (sscanf(line, " %15[^,],%d,%d,%d", opstr, &dest, &s1, &s2) == 4) {
            program[program_len++] = (Instruction){ parse_op(opstr), dest, s1, s2 };
        }
    }
    fclose(f);
    return program_len > 0;
}

/* ---------------------------------------------------------------------
 * load_kernel()
 *   Replace this with a real loader reading the team's seeded kernel
 *   emitted by gen_tomasulo_kernel.py once available. For now, this
 *   sample kernel is deliberately constructed to force a THREE-WAY
 *   simultaneous CDB completion (exercising the Week 4 dual-CDB
 *   extension):
 *     I0 has no dependency and broadcasts first. I1 and I2 both READ
 *     I0's result (F2), so both become ready the instant I0 broadcasts
 *     and both begin executing on the very next cycle. I3 is issued
 *     one cycle later, by which time F2 is already resolved in the
 *     register file, so I3 ALSO begins executing immediately on issue
 *     -- landing on the exact same start cycle as I1 and I2. With
 *     identical ADD.D latency, I1, I2, and I3 all finish in the SAME
 *     cycle and fill all 3 Adder reservation stations simultaneously.
 *     I4 then depends on two of those results, so it also stalls on a
 *     structural hazard (no free Adder RS) until one frees up --
 *     showing the interaction between CDB contention and structural
 *     stalls.
 * ------------------------------------------------------------------- */
static void load_kernel(void) {
    program_len = 0;
    program[program_len++] = (Instruction){ OP_ADDD, /*dest*/2,  /*s1*/4,  /*s2*/6  }; /* I0: no dep       */
    program[program_len++] = (Instruction){ OP_ADDD, /*dest*/10, /*s1*/2,  /*s2*/8  }; /* I1: dep on I0    */
    program[program_len++] = (Instruction){ OP_ADDD, /*dest*/16, /*s1*/2,  /*s2*/12 }; /* I2: dep on I0    */
    program[program_len++] = (Instruction){ OP_ADDD, /*dest*/22, /*s1*/2,  /*s2*/14 }; /* I3: F2 already resolved by issue time -> starts same cycle as I1/I2 */
    program[program_len++] = (Instruction){ OP_SUBD, /*dest*/30, /*s1*/10, /*s2*/16 }; /* I4: dep on I1 and I2 */
}

/* =======================================================================
 * issue()  --  IMPLEMENTED (Week 2 requirement)
 *
 * Contract:
 *   - Issues at most one instruction per call, in strict program order.
 *   - Returns true if an instruction issued, false otherwise (either
 *     the program is exhausted, or a structural hazard stalled issue
 *     because no reservation station of the needed type is free).
 *   - Snapshots each source operand: if the register-status table
 *     shows no pending producer (-1), the CURRENT register-file value
 *     is captured into Vj/Vk. Otherwise the PRODUCING TAG is captured
 *     into Qj/Qk, and the value is filled in later by write_result()
 *     (Week 3) when that tag broadcasts on the CDB.
 *   - Performs register renaming: reg_status[dest] is overwritten with
 *     this reservation station's own tag. This is precisely what
 *     eliminates WAR and WAW hazards -- any later instruction reading
 *     or rewriting the same architectural register gets THIS
 *     instruction's tag (or a still-newer one), never a stale one.
 * ===================================================================== */
static bool issue(int cycle) {
    if (next_to_issue >= program_len) return false;

    Instruction *ins = &program[next_to_issue];

    bool is_add = (ins->op == OP_ADDD || ins->op == OP_SUBD);
    ReservationStation *pool = is_add ? add_rs : mul_rs;
    int pool_size            = is_add ? NUM_ADD_RS : NUM_MUL_RS;

    /* Find a free reservation station of the correct functional-unit
     * type. If none is free, this is a structural hazard: issue must
     * stall (per the project brief's "report a structural-hazard
     * stall if exceeded" requirement). */
    int free_slot = -1;
    for (int i = 0; i < pool_size; i++) {
        if (!pool[i].busy) { free_slot = i; break; }
    }
    if (free_slot == -1) {
        printf("Cycle %2d: ISSUE stalled for I%d (%s) - structural hazard: "
               "no free %s reservation station\n",
               cycle, next_to_issue, op_name(ins->op),
               is_add ? "Adder" : "Multiplier");
        return false;
    }

    ReservationStation *rs = &pool[free_slot];
    rs->busy        = true;
    rs->op          = ins->op;
    rs->dest        = ins->dest;
    rs->instr_index = next_to_issue;
    rs->tag         = is_add ? tag_of_add_rs(free_slot) : tag_of_mul_rs(free_slot);
    rs->executing    = false;
    rs->result_ready = false;

    /* --- Operand 1 --- */
    if (reg_status[ins->src1] == -1) {
        rs->Vj = reg_file[ins->src1];
        rs->Qj = -1;
    } else {
        rs->Qj = reg_status[ins->src1];
    }

    /* --- Operand 2 --- */
    if (reg_status[ins->src2] == -1) {
        rs->Vk = reg_file[ins->src2];
        rs->Qk = -1;
    } else {
        rs->Qk = reg_status[ins->src2];
    }

    /* --- Register renaming: eliminates WAR/WAW on ins->dest --- */
    reg_status[ins->dest] = rs->tag;

    printf("Cycle %2d: ISSUE   I%d (%s F%d,F%d,F%d) -> %s RS[tag=%d] "
           "Qj=%d Qk=%d Vj=%s Vk=%s\n",
           cycle, next_to_issue, op_name(ins->op),
           ins->dest, ins->src1, ins->src2,
           is_add ? "ADD" : "MUL", rs->tag, rs->Qj, rs->Qk,
           rs->Qj == -1 ? "known" : "pending",
           rs->Qk == -1 ? "known" : "pending");

    next_to_issue++;
    trace_log(cycle, "issue", rs->tag, op_name(ins->op), ins->dest, 0.0);
    return true;
}

/* =======================================================================
 * execute()  --  IMPLEMENTED (Week 3 requirement)
 *
 *   - A station may begin execution only once Qj == -1 && Qk == -1
 *     (both operands ready).
 *   - Once started, it counts down its functional-unit latency
 *     (ADD_LATENCY = 2, MUL_LATENCY = 6, per the project brief's
 *     H&P-illustrative figures).
 *   - On reaching zero, it computes the result and sets result_ready.
 *     It does NOT write anywhere else yet -- that is write_result()'s
 *     job, gated by CDB arbitration (only one broadcast per cycle).
 * ===================================================================== */
static double compute(OpType op, double a, double b) {
    switch (op) {
        case OP_ADDD: return a + b;
        case OP_SUBD: return a - b;
        case OP_MULD: return a * b;
        case OP_DIVD: return (b != 0.0) ? (a / b) : 0.0;
    }
    return 0.0;
}

static int latency_for(OpType op) {
    return (op == OP_ADDD || op == OP_SUBD) ? ADD_LATENCY : MUL_LATENCY;
}

static void execute_one(ReservationStation *rs, int cycle) {
    if (!rs->busy || rs->result_ready) return;

    if (!rs->executing) {
        /* Can only begin once both operands are known. */
        if (rs->Qj == -1 && rs->Qk == -1) {
            rs->executing = true;
            rs->timer = latency_for(rs->op);
            printf("Cycle %2d: EXEC    RS[tag=%d] (%s) begins execution "
                   "(operands ready)\n", cycle, rs->tag, op_name(rs->op));
        }
        return; /* still waiting on an operand */
    }

    /* Already executing: count down. */
    rs->timer--;
    if (rs->timer == 0) {
        rs->result       = compute(rs->op, rs->Vj, rs->Vk);
        rs->result_ready = true;
        printf("Cycle %2d: EXEC    RS[tag=%d] (%s) finishes execution, "
               "result=%.2f (waiting for CDB)\n",
               cycle, rs->tag, op_name(rs->op), rs->result);
        trace_log(cycle, "exec_done", rs->tag, op_name(rs->op), rs->dest, rs->result);
    }
}

static void execute(int cycle) {
    for (int i = 0; i < NUM_ADD_RS; i++) execute_one(&add_rs[i], cycle);
    for (int i = 0; i < NUM_MUL_RS; i++) execute_one(&mul_rs[i], cycle);
}

/* =======================================================================
 * write_result()  --  IMPLEMENTED (Week 3), EXTENDED (Week 4: 2nd CDB)
 *
 *   In each cycle, up to `active_cdb_count` reservation stations may
 *   broadcast (1 baseline, 2 with the Week 4 extension enabled). Each
 *   broadcasting station's result:
 *     1. Updates reg_file[dest] and clears reg_status[dest] if it
 *        still points at this producer's tag.
 *     2. Is snooped by every OTHER busy reservation station: any
 *        Qj/Qk matching the broadcasting tag captures the value and
 *        clears to -1.
 *     3. Frees the producing station (busy = false).
 *   Any station still result_ready after all CDB slots for this cycle
 *   are used is DEFERRED (left as-is) and reconsidered next cycle.
 * ===================================================================== */
static int collect_ready(ReservationStation **out) {
    /* Fixed-priority order: Adder stations (low->high index) first,
     * then Multiplier stations (low->high index). */
    int n = 0;
    for (int i = 0; i < NUM_ADD_RS; i++)
        if (add_rs[i].result_ready) out[n++] = &add_rs[i];
    for (int i = 0; i < NUM_MUL_RS; i++)
        if (mul_rs[i].result_ready) out[n++] = &mul_rs[i];
    return n;
}

static void broadcast_one(ReservationStation *winner, int cycle, int cdb_index) {
    printf("Cycle %2d: CDB%d     RS[tag=%d] (%s) broadcasts F%d = %.2f\n",
           cycle, cdb_index, winner->tag, op_name(winner->op), winner->dest,
           winner->result);
    trace_log(cycle, "broadcast", winner->tag, op_name(winner->op),
              winner->dest, winner->result);

    /* Commit to the register file; clear register-status only if it
     * still points at THIS producer (a later instruction may already
     * have been renamed onto this same architectural register). */
    reg_file[winner->dest] = winner->result;
    if (reg_status[winner->dest] == winner->tag) {
        reg_status[winner->dest] = -1;
    }

    /* Snoop: every other busy station watching this tag captures the
     * value into its own Vj/Vk and clears the corresponding Q. */
    ReservationStation *pools[2] = { add_rs, mul_rs };
    int sizes[2] = { NUM_ADD_RS, NUM_MUL_RS };
    for (int p = 0; p < 2; p++) {
        for (int i = 0; i < sizes[p]; i++) {
            ReservationStation *rs = &pools[p][i];
            if (rs == winner || !rs->busy) continue;
            if (rs->Qj == winner->tag) { rs->Vj = winner->result; rs->Qj = -1; }
            if (rs->Qk == winner->tag) { rs->Vk = winner->result; rs->Qk = -1; }
        }
    }

    /* Free the producing station for reuse. */
    winner->busy         = false;
    winner->executing    = false;
    winner->result_ready = false;
}

static void write_result(int cycle) {
    ReservationStation *ready[NUM_ADD_RS + NUM_MUL_RS];
    int ready_count = collect_ready(ready);
    if (ready_count == 0) return;

    int slots = active_cdb_count;
    if (slots > MAX_CDB) slots = MAX_CDB;

    int broadcast_count = (ready_count < slots) ? ready_count : slots;

    if (ready_count > slots) {
        printf("Cycle %2d: CDB      ARBITRATION: %d stations ready, only "
               "%d CDB(s) available; %d station(s) DEFERRED to next "
               "cycle (fixed priority policy)\n",
               cycle, ready_count, slots, ready_count - slots);
    }

    for (int i = 0; i < broadcast_count; i++) {
        broadcast_one(ready[i], cycle, i + 1);
    }
}

/* ---------------------------------------------------------------------
 * validate_war_waw_example()
 *
 * WEEK 2 CRITICAL GATE. Hand-traces:
 *     I0: ADD.D F2, F4, F6
 *     I1: MUL.D F2, F2, F8      (reuses F2 as both a source and dest)
 *
 * Expected behaviour straight out of issue():
 *   - I0 issues into some ADD RS (call its tag T0); reg_status[F2] = T0.
 *   - I1 issues into a MUL RS. Its src1 (F2) sees reg_status[F2] == T0,
 *     so Qj = T0 (NOT a stale/incorrect value). Its dest (F2) then gets
 *     RENAMED: reg_status[F2] is overwritten with I1's own MUL tag.
 *   - This is exactly what prevents a WAR hazard: a hypothetical third
 *     instruction reading F2 after I1 issues will correctly wait on
 *     I1's tag, never on I0's stale producer.
 * ------------------------------------------------------------------- */
static void validate_war_waw_example(void) {
    init_state();
    program_len = 0;
    program[program_len++] = (Instruction){ OP_ADDD, 2, 4, 6 };
    program[program_len++] = (Instruction){ OP_MULD, 2, 2, 8 };

    printf("\n--- WEEK 2 VALIDATION CHECKPOINT: ADD.D F2,F4,F6 -> "
           "MUL.D F2,F2,F8 ---\n");

    int cycle = 1;
    bool ok0 = issue(cycle++);
    assert(ok0 && "I0 should issue successfully");
    int add_tag = add_rs[0].tag;               /* I0's producing tag   */
    assert(reg_status[2] == add_tag &&
           "reg_status[F2] must point at I0's ADD RS tag after I0 issues");

    bool ok1 = issue(cycle++);
    assert(ok1 && "I1 should issue successfully");
    assert(mul_rs[0].Qj == add_tag &&
           "I1's Qj must equal I0's tag (true RAW dependency correctly "
           "captured)");
    assert(reg_status[2] == mul_rs[0].tag &&
           "reg_status[F2] must be RENAMED to I1's own MUL RS tag "
           "(this is the WAR-hazard-eliminating step)");
    assert(reg_status[2] != add_tag &&
           "reg_status[F2] must NO LONGER point at I0's stale tag");

    printf("PASS: register renaming correctly eliminates the WAR hazard "
           "on F2.\n");
    printf("      I0 tag=%d, I1 tag=%d, reg_status[F2] now = %d\n\n",
           add_tag, mul_rs[0].tag, reg_status[2]);
}

/* ---------------------------------------------------------------------
 * all_done() / run_to_completion()
 * ------------------------------------------------------------------- */
static bool all_done(void) {
    if (next_to_issue < program_len) return false;
    for (int i = 0; i < NUM_ADD_RS; i++) if (add_rs[i].busy) return false;
    for (int i = 0; i < NUM_MUL_RS; i++) if (mul_rs[i].busy) return false;
    return true;
}

/* ---------------------------------------------------------------------
 * run_kernel_with_cdb_count()
 *   Resets simulator state, seeds registers, loads the Week 4 kernel,
 *   and runs it to completion with the given number of active CDBs.
 *   Returns the number of cycles taken.
 * ------------------------------------------------------------------- */
static int run_kernel_with_cdb_count(int cdb_count, const char *trace_path) {
    active_cdb_count = cdb_count;

    init_state();
    /* Seed pure-input source registers so results are meaningful in
     * the trace/report. Only used when falling back to the built-in
     * demo kernel (a file-loaded seeded kernel brings its own inputs
     * via gen_tomasulo_kernel.py's register initialization, if any). */
    reg_file[4]  = 2.0;  reg_file[6]  = 3.0;   /* I0 inputs -> F2  = 5  */
    reg_file[8]  = 1.0;                         /* I1's 2nd source        */
    reg_file[12] = 4.0;                         /* I2's 2nd source        */
    reg_file[14] = 10.0;                        /* I3's 2nd source        */

    /* PYTHON INTEGRATION: try the team's seeded kernel first; fall
     * back to the built-in demo kernel if it isn't present yet. */
    if (!load_kernel_from_file("kernel.csv")) {
        load_kernel();
    }

    if (trace_path) {
        trace_csv = fopen(trace_path, "w");
        if (trace_csv) {
            fprintf(trace_csv, "cycle,event,tag,op,dest,value,add_busy,"
                                "mul_busy,ipc_so_far\n");
        }
    }

    printf("\n--- WEEK 4: running kernel with %d active CDB(s) "
           "(ADD.D lat=%d) ---\n", cdb_count, ADD_LATENCY);

    int cycle = 0;
    int max_cycles = 100;
    while (!all_done() && cycle < max_cycles) {
        cycle++;
        issue(cycle);
        execute(cycle);
        write_result(cycle);
    }

    printf("Finished after %d cycles for %d instructions (IPC = %.3f).\n",
           cycle, program_len, (double)program_len / cycle);

    printf("Final values: F2=%.2f F10=%.2f F16=%.2f F22=%.2f F30=%.2f\n",
           reg_file[2], reg_file[10], reg_file[16], reg_file[22], reg_file[30]);
    printf("Expected:     F2=5.00 F10=6.00 F16=9.00 F22=15.00 F30=-3.00\n");

    if (trace_csv) { fclose(trace_csv); trace_csv = NULL; }
    return cycle;
}

/* ---------------------------------------------------------------------
 * main()
 * ------------------------------------------------------------------- */
int main(void) {
    /* Required Week-2 gate: must still pass before proceeding. */
    validate_war_waw_example();

    /* Week 4: run the SAME kernel once with 1 CDB (baseline) and once
     * with 2 CDBs (extension), and report the measured speedup. This
     * is the direct evidence the Week 4 deliverable calls for. */
    int cycles_1cdb = run_kernel_with_cdb_count(1, "trace_1cdb.csv");
    int cycles_2cdb = run_kernel_with_cdb_count(2, "trace_2cdb.csv");

    printf("\n===================== WEEK 4: CDB COMPARISON ==================\n");
    printf("1 CDB : %d cycles\n", cycles_1cdb);
    printf("2 CDBs: %d cycles\n", cycles_2cdb);
    if (cycles_2cdb > 0) {
        printf("Speedup from 2nd CDB: %.2fx\n",
               (double)cycles_1cdb / (double)cycles_2cdb);
    }

    return 0;
}
