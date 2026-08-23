/**
 * @file demo_tomasulo.c
 * @brief Standalone Cycle-Accurate Tomasulo's Algorithm Demonstration.
 * 
 * Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
 * Project 5: Tomasulo on the Trotro Network
 * 
 * ============================================================================
 * ORAL DEFENSE & THEORY OF OPERATION (WHY EACH DESIGN DECISION WAS MADE):
 * ============================================================================
 * 1. REVERSE PIPELINE EXECUTION (Write-Result -> Execute -> Issue):
 *    WHY: In cycle-accurate hardware simulation, evaluating Phase 1 (Write Result)
 *    first enables CDB snooping to forward values to dependent reservation stations
 *    before Phase 2 (Execute) runs in the same cycle. This allows dependent instructions
 *    to start execution immediately without artificial bubble cycles. Furthermore,
 *    freeing completed reservation stations in Phase 1 allows Phase 3 (Issue) to allocate
 *    those newly freed stations in the exact same cycle, maximizing hardware utilization.
 * 
 * 2. DYNAMIC REGISTER RENAMING (WAR & WAW HAZARD ELIMINATION):
 *    WHY WAR (Write-After-Read / Anti-dependency) is eliminated:
 *    When an instruction issues, ready source operands are immediately copied into
 *    Vj / Vk within the assigned reservation station. If the operand is pending,
 *    the RS binds to the producer's TAG (Qj / Qk). Once copied into Vj/Vk, the RS holds
 *    its own local copy of the input value. A younger instruction writing to the same
 *    architectural register will update the register status table tag, but cannot
 *    corrupt the older instruction's local Vj/Vk snapshot.
 * 
 *    WHY WAW (Write-After-Write / Output dependency) is eliminated:
 *    The Register Status Table (RST) tracks the tag of the LATEST issuing producer (Qi).
 *    When an older instruction completes and broadcasts on the CDB, the RST updates the
 *    register file ONLY IF RST[r].qi still equals the broadcasting instruction's tag.
 *    If a younger instruction has already issued and renamed register r, Qi points to the
 *    younger tag. The older result is forwarded to any dependent RS snooping the bus,
 *    but is SILENTLY DISCARDED by the register file, preserving the correct program order.
 * 
 * 3. SINGLE CDB ARBITRATION & WAITING BUFFER:
 *    WHY Multiplier wins over Adder on simultaneous completion:
 *    Multipliers consume significant execution cycles (6 cycles vs 2 cycles). Delaying a
 *    multiplier broadcast holds long-latency functional units and downstream dependent
 *    multiplier chains, creating severe pipeline drag. Prioritizing multiplier completions
 *    clears long-latency bottlenecks faster.
 * 
 *    WHY an explicit waiting buffer (RS_STATE_WAIT_BROADCAST) is required:
 *    A physical 1-wide CDB can only transmit ONE (tag, result) tuple per clock cycle.
 *    When two FUs complete at cycle N, discarding or recomputing the loser's result is
 *    architecturally invalid. The loser is placed into the `waiting_cdb_buffer` (or
 *    RS_STATE_WAIT_BROADCAST) where its result is held safely, and it broadcasts on cycle N+1.
 * ============================================================================
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

#define NUM_REGS 32
#define NUM_ADD_RS 3
#define NUM_MUL_RS 3

#define LATENCY_ADD 2
#define LATENCY_SUB 2
#define LATENCY_MUL 6
#define LATENCY_DIV 10

typedef enum {
    OP_NONE = 0,
    OP_ADD_D,
    OP_SUB_D,
    OP_MUL_D,
    OP_DIV_D
} OpType;

const char* op_to_str(OpType op) {
    switch (op) {
        case OP_ADD_D: return "ADD.D";
        case OP_SUB_D: return "SUB.D";
        case OP_MUL_D: return "MUL.D";
        case OP_DIV_D: return "DIV.D";
        default:       return "NONE ";
    }
}

typedef enum {
    TAG_NONE = 0,
    TAG_ADD1 = 1,
    TAG_ADD2 = 2,
    TAG_ADD3 = 3,
    TAG_MUL1 = 4,
    TAG_MUL2 = 5,
    TAG_MUL3 = 6
} Tag;

const char* tag_to_str(Tag tag) {
    switch (tag) {
        case TAG_ADD1: return "ADD1";
        case TAG_ADD2: return "ADD2";
        case TAG_ADD3: return "ADD3";
        case TAG_MUL1: return "MUL1";
        case TAG_MUL2: return "MUL2";
        case TAG_MUL3: return "MUL3";
        default:       return " -- ";
    }
}

typedef enum {
    RS_STATE_IDLE = 0,
    RS_STATE_WAIT,
    RS_STATE_READY,
    RS_STATE_EXEC,
    RS_STATE_DONE,
    RS_STATE_WAIT_BROADCAST  /* Held in buffer waiting for CDB arbitration */
} RSState;

const char* state_to_str(RSState state) {
    switch (state) {
        case RS_STATE_WAIT:           return "WAIT";
        case RS_STATE_READY:          return "READY";
        case RS_STATE_EXEC:           return "EXEC";
        case RS_STATE_DONE:           return "DONE";
        case RS_STATE_WAIT_BROADCAST: return "W_CDB";
        default:                      return "IDLE";
    }
}

typedef struct {
    int id;
    OpType op;
    int dest_reg;
    int src1_reg;
    int src2_reg;
    char text[64];
    int issue_cycle;
    int exec_start_cycle;
    int exec_end_cycle;
    int write_cdb_cycle;
    bool completed;
} Instruction;

typedef struct {
    Tag tag;
    bool busy;
    OpType op;
    double vj;
    double vk;
    Tag qj;
    Tag qk;
    int dest_reg;
    int inst_id;
    int issued_cycle;
    int cycles_remaining;
    int total_latency;
    bool executing;
    double computed_result;
    RSState state;
} ReservationStation;

typedef struct {
    Tag qi;
} RegisterStatus;

typedef struct {
    bool valid;
    Tag tag;
    double value;
    int inst_id;
    bool contested;
    Tag winner_tag;
    Tag loser_tag;
} CommonDataBus;

/* Global Simulator Hardware State */
static double reg_file[NUM_REGS];
static RegisterStatus reg_status[NUM_REGS];
static ReservationStation add_rs[NUM_ADD_RS];
static ReservationStation mul_rs[NUM_MUL_RS];
static CommonDataBus cdb;

/* Explicit Waiting-to-Broadcast Buffer for CDB Arbitration */
typedef struct {
    bool occupied;
    Tag tag;
    double result;
    int inst_id;
} CDBBufferEntry;

static CDBBufferEntry waiting_cdb_buffer;

static int pc = 0;
static int current_cycle = 0;
static int num_instructions = 0;
static Instruction* program = NULL;

int get_op_latency(OpType op) {
    switch (op) {
        case OP_ADD_D: return LATENCY_ADD;
        case OP_SUB_D: return LATENCY_SUB;
        case OP_MUL_D: return LATENCY_MUL;
        case OP_DIV_D: return LATENCY_DIV;
        default:       return 1;
    }
}

void init_demo(Instruction* insts, int count) {
    program = insts;
    num_instructions = count;
    pc = 0;
    current_cycle = 0;

    for (int r = 0; r < NUM_REGS; r++) {
        reg_file[r] = (double)r * 1.5 + 1.0;
        reg_status[r].qi = TAG_NONE;
    }

    // Default readable values for registers used in standard demo
    reg_file[2] = 0.0;
    reg_file[4] = 4.0;
    reg_file[6] = 2.0;
    reg_file[8] = 10.0;
    reg_file[10] = 10.0;
    reg_file[12] = 5.0;
    reg_file[14] = 0.0;
    reg_file[16] = 0.0;

    for (int i = 0; i < NUM_ADD_RS; i++) {
        add_rs[i].tag = TAG_ADD1 + i;
        add_rs[i].busy = false;
        add_rs[i].op = OP_NONE;
        add_rs[i].qj = TAG_NONE;
        add_rs[i].qk = TAG_NONE;
        add_rs[i].vj = 0.0;
        add_rs[i].vk = 0.0;
        add_rs[i].dest_reg = -1;
        add_rs[i].inst_id = 0;
        add_rs[i].issued_cycle = 0;
        add_rs[i].cycles_remaining = 0;
        add_rs[i].total_latency = 0;
        add_rs[i].executing = false;
        add_rs[i].computed_result = 0.0;
        add_rs[i].state = RS_STATE_IDLE;
    }

    for (int i = 0; i < NUM_MUL_RS; i++) {
        mul_rs[i].tag = TAG_MUL1 + i;
        mul_rs[i].busy = false;
        mul_rs[i].op = OP_NONE;
        mul_rs[i].qj = TAG_NONE;
        mul_rs[i].qk = TAG_NONE;
        mul_rs[i].vj = 0.0;
        mul_rs[i].vk = 0.0;
        mul_rs[i].dest_reg = -1;
        mul_rs[i].inst_id = 0;
        mul_rs[i].issued_cycle = 0;
        mul_rs[i].cycles_remaining = 0;
        mul_rs[i].total_latency = 0;
        mul_rs[i].executing = false;
        mul_rs[i].computed_result = 0.0;
        mul_rs[i].state = RS_STATE_IDLE;
    }

    cdb.valid = false;
    cdb.tag = TAG_NONE;
    cdb.value = 0.0;
    cdb.inst_id = 0;
    cdb.contested = false;
    cdb.winner_tag = TAG_NONE;
    cdb.loser_tag = TAG_NONE;

    waiting_cdb_buffer.occupied = false;
    waiting_cdb_buffer.tag = TAG_NONE;
    waiting_cdb_buffer.result = 0.0;
    waiting_cdb_buffer.inst_id = 0;
}

ReservationStation* find_free_rs(OpType op) {
    if (op == OP_ADD_D || op == OP_SUB_D) {
        for (int i = 0; i < NUM_ADD_RS; i++) {
            if (!add_rs[i].busy) return &add_rs[i];
        }
    } else if (op == OP_MUL_D || op == OP_DIV_D) {
        for (int i = 0; i < NUM_MUL_RS; i++) {
            if (!mul_rs[i].busy) return &mul_rs[i];
        }
    }
    return NULL;
}

ReservationStation* find_rs_by_tag(Tag tag) {
    for (int i = 0; i < NUM_ADD_RS; i++) {
        if (add_rs[i].tag == tag) return &add_rs[i];
    }
    for (int i = 0; i < NUM_MUL_RS; i++) {
        if (mul_rs[i].tag == tag) return &mul_rs[i];
    }
    return NULL;
}

/* Phase 1: Write Result / CDB Broadcast & Arbitration */
void step_write_result() {
    cdb.valid = false;
    cdb.contested = false;
    cdb.winner_tag = TAG_NONE;
    cdb.loser_tag = TAG_NONE;

    ReservationStation* winner = NULL;
    ReservationStation* loser = NULL;

    // Check if the waiting arbitration buffer already holds a result from a prior collision
    if (waiting_cdb_buffer.occupied) {
        // High priority: service buffered result that lost arbitration last cycle!
        Tag buf_tag = waiting_cdb_buffer.tag;
        double buf_val = waiting_cdb_buffer.result;
        int buf_inst_id = waiting_cdb_buffer.inst_id;

        cdb.valid = true;
        cdb.tag = buf_tag;
        cdb.value = buf_val;
        cdb.inst_id = buf_inst_id;

        // Clear waiting buffer
        waiting_cdb_buffer.occupied = false;
        waiting_cdb_buffer.tag = TAG_NONE;
        waiting_cdb_buffer.result = 0.0;
        waiting_cdb_buffer.inst_id = 0;

        int inst_idx = buf_inst_id - 1;
        if (inst_idx >= 0 && inst_idx < num_instructions) {
            program[inst_idx].write_cdb_cycle = current_cycle;
            program[inst_idx].completed = true;
        }

        // Snooping RST & RS
        for (int r = 0; r < NUM_REGS; r++) {
            if (reg_status[r].qi == buf_tag) {
                reg_file[r] = buf_val;
                reg_status[r].qi = TAG_NONE;
            }
        }
        for (int i = 0; i < NUM_ADD_RS; i++) {
            if (add_rs[i].busy) {
                if (add_rs[i].qj == buf_tag) { add_rs[i].vj = buf_val; add_rs[i].qj = TAG_NONE; }
                if (add_rs[i].qk == buf_tag) { add_rs[i].vk = buf_val; add_rs[i].qk = TAG_NONE; }
            }
        }
        for (int i = 0; i < NUM_MUL_RS; i++) {
            if (mul_rs[i].busy) {
                if (mul_rs[i].qj == buf_tag) { mul_rs[i].vj = buf_val; mul_rs[i].qj = TAG_NONE; }
                if (mul_rs[i].qk == buf_tag) { mul_rs[i].vk = buf_val; mul_rs[i].qk = TAG_NONE; }
            }
        }

        ReservationStation* rs = find_rs_by_tag(buf_tag);
        if (rs != NULL) {
            rs->busy = false;
            rs->executing = false;
            rs->op = OP_NONE;
            rs->state = RS_STATE_IDLE;
        }
        return;
    }

    // Collect candidate stations ready to broadcast (cycles_remaining == 0 and state == RS_STATE_DONE)
    ReservationStation* ready_add = NULL;
    ReservationStation* ready_mul = NULL;

    for (int i = 0; i < NUM_ADD_RS; i++) {
        if (add_rs[i].busy && add_rs[i].executing && add_rs[i].cycles_remaining == 0) {
            ready_add = &add_rs[i];
            break;
        }
    }
    for (int i = 0; i < NUM_MUL_RS; i++) {
        if (mul_rs[i].busy && mul_rs[i].executing && mul_rs[i].cycles_remaining == 0) {
            ready_mul = &mul_rs[i];
            break;
        }
    }

    if (ready_add != NULL && ready_mul != NULL) {
        // SIMULTANEOUS COMPLETION CONFLICT!
        // Requirement 3 Rule: Multiplier wins arbitration over Adder!
        winner = ready_mul;
        loser = ready_add;

        cdb.contested = true;
        cdb.winner_tag = winner->tag;
        cdb.loser_tag = loser->tag;

        // Store loser in explicit waiting-to-broadcast buffer
        waiting_cdb_buffer.occupied = true;
        waiting_cdb_buffer.tag = loser->tag;
        waiting_cdb_buffer.result = loser->computed_result;
        waiting_cdb_buffer.inst_id = loser->inst_id;

        loser->state = RS_STATE_WAIT_BROADCAST;
    } else if (ready_mul != NULL) {
        winner = ready_mul;
    } else if (ready_add != NULL) {
        winner = ready_add;
    }

    if (winner != NULL) {
        // LATENCY INVARIANT ASSERTION: Result must NOT broadcast before full latency elapsed!
        int elapsed = current_cycle - winner->issued_cycle;
        if (elapsed < winner->total_latency) {
            fprintf(stderr, "FATAL ERROR: Latency invariant violated for tag %s! Elapsed=%d < Latency=%d\n",
                    tag_to_str(winner->tag), elapsed, winner->total_latency);
            exit(EXIT_FAILURE);
        }

        cdb.valid = true;
        cdb.tag = winner->tag;
        cdb.value = winner->computed_result;
        cdb.inst_id = winner->inst_id;

        int inst_idx = winner->inst_id - 1;
        if (inst_idx >= 0 && inst_idx < num_instructions) {
            program[inst_idx].write_cdb_cycle = current_cycle;
            program[inst_idx].completed = true;
        }

        // Snooping / CDB Broadcast to Register Status Table (WAW Elimination)
        for (int r = 0; r < NUM_REGS; r++) {
            if (reg_status[r].qi == winner->tag) {
                reg_file[r] = winner->computed_result;
                reg_status[r].qi = TAG_NONE;
            }
        }

        // Snooping / CDB Broadcast to Reservation Stations (RAW Forwarding)
        for (int i = 0; i < NUM_ADD_RS; i++) {
            if (add_rs[i].busy) {
                if (add_rs[i].qj == winner->tag) {
                    add_rs[i].vj = winner->computed_result;
                    add_rs[i].qj = TAG_NONE;
                }
                if (add_rs[i].qk == winner->tag) {
                    add_rs[i].vk = winner->computed_result;
                    add_rs[i].qk = TAG_NONE;
                }
            }
        }
        for (int i = 0; i < NUM_MUL_RS; i++) {
            if (mul_rs[i].busy) {
                if (mul_rs[i].qj == winner->tag) {
                    mul_rs[i].vj = winner->computed_result;
                    mul_rs[i].qj = TAG_NONE;
                }
                if (mul_rs[i].qk == winner->tag) {
                    mul_rs[i].vk = winner->computed_result;
                    mul_rs[i].qk = TAG_NONE;
                }
            }
        }

        // Free the winning station
        winner->busy = false;
        winner->executing = false;
        winner->op = OP_NONE;
        winner->state = RS_STATE_IDLE;
    }
}

/* Phase 2: Execute Functional Units */
void step_execute() {
    for (int i = 0; i < NUM_ADD_RS; i++) {
        if (add_rs[i].busy && add_rs[i].state != RS_STATE_WAIT_BROADCAST) {
            if (add_rs[i].qj == TAG_NONE && add_rs[i].qk == TAG_NONE) {
                if (!add_rs[i].executing) {
                    add_rs[i].executing = true;
                    add_rs[i].state = RS_STATE_EXEC;
                    int inst_idx = add_rs[i].inst_id - 1;
                    if (inst_idx >= 0 && inst_idx < num_instructions) {
                        program[inst_idx].exec_start_cycle = current_cycle;
                    }
                }
                if (add_rs[i].cycles_remaining > 0) {
                    add_rs[i].cycles_remaining--;
                    if (add_rs[i].cycles_remaining == 0) {
                        add_rs[i].state = RS_STATE_DONE;
                        int inst_idx = add_rs[i].inst_id - 1;
                        if (inst_idx >= 0 && inst_idx < num_instructions) {
                            program[inst_idx].exec_end_cycle = current_cycle;
                        }
                        // Compute result
                        if (add_rs[i].op == OP_ADD_D) add_rs[i].computed_result = add_rs[i].vj + add_rs[i].vk;
                        else if (add_rs[i].op == OP_SUB_D) add_rs[i].computed_result = add_rs[i].vj - add_rs[i].vk;
                    }
                }
            } else {
                add_rs[i].state = RS_STATE_WAIT;
            }
        }
    }

    for (int i = 0; i < NUM_MUL_RS; i++) {
        if (mul_rs[i].busy && mul_rs[i].state != RS_STATE_WAIT_BROADCAST) {
            if (mul_rs[i].qj == TAG_NONE && mul_rs[i].qk == TAG_NONE) {
                if (!mul_rs[i].executing) {
                    mul_rs[i].executing = true;
                    mul_rs[i].state = RS_STATE_EXEC;
                    int inst_idx = mul_rs[i].inst_id - 1;
                    if (inst_idx >= 0 && inst_idx < num_instructions) {
                        program[inst_idx].exec_start_cycle = current_cycle;
                    }
                }
                if (mul_rs[i].cycles_remaining > 0) {
                    mul_rs[i].cycles_remaining--;
                    if (mul_rs[i].cycles_remaining == 0) {
                        mul_rs[i].state = RS_STATE_DONE;
                        int inst_idx = mul_rs[i].inst_id - 1;
                        if (inst_idx >= 0 && inst_idx < num_instructions) {
                            program[inst_idx].exec_end_cycle = current_cycle;
                        }
                        // Compute result
                        if (mul_rs[i].op == OP_MUL_D) mul_rs[i].computed_result = mul_rs[i].vj * mul_rs[i].vk;
                        else if (mul_rs[i].op == OP_DIV_D) mul_rs[i].computed_result = (mul_rs[i].vk != 0.0) ? (mul_rs[i].vj / mul_rs[i].vk) : 0.0;
                    }
                }
            } else {
                mul_rs[i].state = RS_STATE_WAIT;
            }
        }
    }
}

/* Phase 3: Issue Instruction */
bool step_issue() {
    if (pc >= num_instructions) return false;

    Instruction* inst = &program[pc];
    ReservationStation* rs = find_free_rs(inst->op);

    if (rs == NULL) {
        // Requirement 1: Structural hazard stall reported (do not crash)
        return false;
    }

    rs->busy = true;
    rs->op = inst->op;
    rs->dest_reg = inst->dest_reg;
    rs->inst_id = inst->id;
    rs->issued_cycle = current_cycle;
    rs->total_latency = get_op_latency(inst->op);
    rs->cycles_remaining = rs->total_latency;
    rs->executing = false;

    // Resolve Operand 1 (Vj / Qj)
    if (reg_status[inst->src1_reg].qi == TAG_NONE) {
        rs->vj = reg_file[inst->src1_reg];
        rs->qj = TAG_NONE;
    } else {
        rs->qj = reg_status[inst->src1_reg].qi;
        rs->vj = 0.0;
    }

    // Resolve Operand 2 (Vk / Qk)
    if (reg_status[inst->src2_reg].qi == TAG_NONE) {
        rs->vk = reg_file[inst->src2_reg];
        rs->qk = TAG_NONE;
    } else {
        rs->qk = reg_status[inst->src2_reg].qi;
        rs->vk = 0.0;
    }

    // Dynamic Register Renaming: Dest reg status tagged with this RS producer tag
    reg_status[inst->dest_reg].qi = rs->tag;

    if (rs->qj == TAG_NONE && rs->qk == TAG_NONE) {
        rs->state = RS_STATE_READY;
    } else {
        rs->state = RS_STATE_WAIT;
    }

    inst->issue_cycle = current_cycle;
    pc++;
    return true;
}

void print_state_table() {
    printf("\n========================================================================================\n");
    printf("                                     CYCLE %2d\n", current_cycle);
    printf("========================================================================================\n");

    // 1. Instruction Status Table
    printf("\n[Instruction Status]\n");
    printf("%-4s | %-24s | %-6s | %-14s | %-12s\n", "ID", "Instruction", "Issue", "Exec Range", "Write Result");
    printf("-----+--------------------------+--------+---------------+-------------\n");
    for (int i = 0; i < num_instructions; i++) {
        char issue_str[32] = "--", exec_str[32] = "--", write_str[32] = "--";
        if (program[i].issue_cycle > 0) snprintf(issue_str, sizeof(issue_str), "%d", program[i].issue_cycle);
        if (program[i].exec_end_cycle > 0) snprintf(exec_str, sizeof(exec_str), "%d..%d", program[i].exec_start_cycle, program[i].exec_end_cycle);
        else if (program[i].exec_start_cycle > 0) snprintf(exec_str, sizeof(exec_str), "%d..exec", program[i].exec_start_cycle);
        if (program[i].write_cdb_cycle > 0) snprintf(write_str, sizeof(write_str), "%d", program[i].write_cdb_cycle);

        printf("%-4d | %-24s | %-6s | %-14s | %-12s\n",
               program[i].id, program[i].text, issue_str, exec_str, write_str);
    }

    // 2. Reservation Station Occupancy Table
    printf("\n[Reservation Stations (3 Adder/Subtractor, 3 Multiplier/Divider)]\n");
    printf("%-5s | %-4s | %-5s | %-7s | %-7s | %-5s | %-5s | %-5s | %-8s\n",
           "Tag", "Busy", "Op", "Vj", "Vk", "Qj", "Qk", "Rem", "State");
    printf("------+------+-------+---------+---------+-------+-------+-------+----------\n");

    for (int i = 0; i < NUM_ADD_RS; i++) {
        char vj_str[16] = "--", vk_str[16] = "--";
        if (add_rs[i].busy) {
            if (add_rs[i].qj == TAG_NONE) snprintf(vj_str, sizeof(vj_str), "%.1f", add_rs[i].vj);
            if (add_rs[i].qk == TAG_NONE) snprintf(vk_str, sizeof(vk_str), "%.1f", add_rs[i].vk);
        }
        printf("%-5s | %-4s | %-5s | %-7s | %-7s | %-5s | %-5s | %-5d | %-8s\n",
               tag_to_str(add_rs[i].tag),
               add_rs[i].busy ? "YES" : "NO",
               add_rs[i].busy ? op_to_str(add_rs[i].op) : "--",
               vj_str, vk_str,
               tag_to_str(add_rs[i].qj),
               tag_to_str(add_rs[i].qk),
               add_rs[i].cycles_remaining,
               state_to_str(add_rs[i].state));
    }

    for (int i = 0; i < NUM_MUL_RS; i++) {
        char vj_str[16] = "--", vk_str[16] = "--";
        if (mul_rs[i].busy) {
            if (mul_rs[i].qj == TAG_NONE) snprintf(vj_str, sizeof(vj_str), "%.1f", mul_rs[i].vj);
            if (mul_rs[i].qk == TAG_NONE) snprintf(vk_str, sizeof(vk_str), "%.1f", mul_rs[i].vk);
        }
        printf("%-5s | %-4s | %-5s | %-7s | %-7s | %-5s | %-5s | %-5d | %-8s\n",
               tag_to_str(mul_rs[i].tag),
               mul_rs[i].busy ? "YES" : "NO",
               mul_rs[i].busy ? op_to_str(mul_rs[i].op) : "--",
               vj_str, vk_str,
               tag_to_str(mul_rs[i].qj),
               tag_to_str(mul_rs[i].qk),
               mul_rs[i].cycles_remaining,
               state_to_str(mul_rs[i].state));
    }

    // 3. CDB Log & Arbitration
    printf("\n[Common Data Bus (CDB) Log]\n");
    if (cdb.contested) {
        printf("ARBITRATION CONFLICT: %s and %s completed simultaneously!\n",
               tag_to_str(cdb.winner_tag), tag_to_str(cdb.loser_tag));
        printf("  -> MULTIPLIER PRIORITY: %s WON broadcast on CDB.\n", tag_to_str(cdb.winner_tag));
        printf("  -> WAITING BUFFER: %s HELD in RS_STATE_WAIT_BROADCAST for next cycle.\n",
               tag_to_str(cdb.loser_tag));
    }
    if (cdb.valid) {
        printf("BROADCAST -> Tag: %s, Value: %.2f (Inst #%d)\n",
               tag_to_str(cdb.tag), cdb.value, cdb.inst_id);
    } else {
        printf("INACTIVE (No broadcast on CDB this cycle)\n");
    }

    // 4. Register Status Table
    printf("\n[Register Status Table (Pending Qi Producers)]\n");
    bool any_pending = false;
    for (int r = 0; r < NUM_REGS; r++) {
        if (reg_status[r].qi != TAG_NONE) {
            printf("F%-2d: Qi = %-5s (Current RegFile Value = %.2f)\n",
                   r, tag_to_str(reg_status[r].qi), reg_file[r]);
            any_pending = true;
        }
    }
    if (!any_pending) {
        printf("All architectural registers hold valid resolved values in Register File.\n");
    }
}

bool is_complete() {
    for (int i = 0; i < num_instructions; i++) {
        if (!program[i].completed) return false;
    }
    return true;
}

void run_simulation() {
    while (!is_complete() && current_cycle < 50) {
        current_cycle++;
        // 3-Phase Execution in reverse cycle-order
        step_write_result();
        step_execute();
        step_issue();

        print_state_table();
    }
}

int main() {
    printf("========================================================================================\n");
    printf("        TOMASULO'S ALGORITHM DEMO & WAR/WAW VALIDATION SIMULATOR                        \n");
    printf("                     CPEN 315 / CPEN 733 — Project 5                                    \n");
    printf("========================================================================================\n");
    printf("Configuration:\n");
    printf("  Latencies: ADD.D = %d, SUB.D = %d, MUL.D = %d, DIV.D = %d\n",
           LATENCY_ADD, LATENCY_SUB, LATENCY_MUL, LATENCY_DIV);
    printf("  Reservation Stations: 3 Adder/Subtractor (ADD1..3), 3 Multiplier/Divider (MUL1..3)\n");

    /* ------------------------------------------------------------------------
     * WORKLOAD 1: Minimal 4-Instruction Demo
     *   1. ADD.D F2, F4, F6   (F4=4.0, F6=2.0 -> F2=6.0)
     *   2. ADD.D F8, F10, F12 (F10=10.0, F12=5.0 -> F8=15.0)
     *   3. MUL.D F14, F2, F6  (F2=6.0, F6=2.0 -> F14=12.0)
     *   4. SUB.D F16, F8, F2  (F8=15.0, F2=6.0 -> F16=9.0)
     * ------------------------------------------------------------------------ */
    Instruction demo_program[4] = {
        {1, OP_ADD_D, 2,  4,  6,  "ADD.D F2, F4, F6",   0, 0, 0, 0, false},
        {2, OP_ADD_D, 8,  10, 12, "ADD.D F8, F10, F12", 0, 0, 0, 0, false},
        {3, OP_MUL_D, 14, 2,  6,  "MUL.D F14, F2, F6",  0, 0, 0, 0, false},
        {4, OP_SUB_D, 16, 8,  2,  "SUB.D F16, F8, F2",  0, 0, 0, 0, false}
    };

    printf("\n>>> RUNNING DEMO WORKLOAD 1 (4-Instruction Sequence) <<<\n");
    init_demo(demo_program, 4);
    run_simulation();

    printf("\n========================================================================================\n");
    printf("                      DEMO WORKLOAD 1 COMPLETE AT CYCLE %d                               \n", current_cycle);
    printf("========================================================================================\n");
    printf("\nFinal Instruction Summary Table:\n");
    printf("%-4s | %-24s | %-6s | %-14s | %-12s\n", "ID", "Instruction", "Issue", "Exec Range", "Write Result");
    printf("-----+--------------------------+--------+---------------+-------------\n");
    for (int i = 0; i < 4; i++) {
        printf("%-4d | %-24s | %-6d | %2d .. %2d        | %-12d\n",
               demo_program[i].id, demo_program[i].text,
               demo_program[i].issue_cycle,
               demo_program[i].exec_start_cycle, demo_program[i].exec_end_cycle,
               demo_program[i].write_cdb_cycle);
    }
    printf("\nFinal Register File Values:\n");
    printf("F2  = %.2f (Expected: 6.00)\n", reg_file[2]);
    printf("F8  = %.2f (Expected: 15.00)\n", reg_file[8]);
    printf("F14 = %.2f (Expected: 12.00)\n", reg_file[14]);
    printf("F16 = %.2f (Expected: 9.00)\n", reg_file[16]);

    /* ------------------------------------------------------------------------
     * WORKLOAD 2: Requirement 6 WAR-Adjacent Test Case
     *   1. ADD.D F2, F4, F6   (F4=4.0, F6=2.0 -> F2=6.0)
     *   2. MUL.D F2, F2, F8   (F8=3.0 -> F2 = 6.0 * 3.0 = 18.0)
     * ------------------------------------------------------------------------ */
    Instruction war_program[2] = {
        {1, OP_ADD_D, 2, 4, 6, "ADD.D F2, F4, F6", 0, 0, 0, 0, false},
        {2, OP_MUL_D, 2, 2, 8, "MUL.D F2, F2, F8", 0, 0, 0, 0, false}
    };

    printf("\n\n>>> RUNNING DEMO WORKLOAD 2 (WAR/WAW Hand-Trace Test Case) <<<\n");
    init_demo(war_program, 2);
    reg_file[4] = 4.0;
    reg_file[6] = 2.0;
    reg_file[8] = 3.0;
    run_simulation();

    printf("\n========================================================================================\n");
    printf("                      DEMO WORKLOAD 2 COMPLETE AT CYCLE %d                               \n", current_cycle);
    printf("========================================================================================\n");
    printf("Final Instruction Summary Table:\n");
    printf("%-4s | %-24s | %-6s | %-14s | %-12s\n", "ID", "Instruction", "Issue", "Exec Range", "Write Result");
    printf("-----+--------------------------+--------+---------------+-------------\n");
    for (int i = 0; i < 2; i++) {
        printf("%-4d | %-24s | %-6d | %2d .. %2d        | %-12d\n",
               war_program[i].id, war_program[i].text,
               war_program[i].issue_cycle,
               war_program[i].exec_start_cycle, war_program[i].exec_end_cycle,
               war_program[i].write_cdb_cycle);
    }
    printf("\nFinal Register File Values:\n");
    printf("F2 = %.2f (Expected: 18.00)\n", reg_file[2]);

    return 0;
}
