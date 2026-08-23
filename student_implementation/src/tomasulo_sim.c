/**
 * @file tomasulo_sim.c
 * @brief Cycle-Accurate Tomasulo's Algorithm Simulator.
 * 
 * Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
 * Project 5: Tomasulo on the Trotro Network
 * 
 * ============================================================================
 * ARCHITECTURAL IMPLEMENTATION & THEORY OF OPERATION:
 * ============================================================================
 * 1. REVERSE PIPELINE EXECUTION (Write-Result -> Execute -> Issue):
 *    Within every clock cycle, the three phases of Tomasulo's algorithm are
 *    evaluated in reverse order:
 *      Phase 1: Write Result / CDB Broadcast & Distributed Snooping
 *      Phase 2: Execute / Functional Unit Countdown
 *      Phase 3: Issue / Reservation Station Allocation & Qi Tagging
 *    
 *    WHY:
 *    - Forwarding in Phase 1 clears completed reservation stations and forwards
 *      the computed value to waiting stations (Qj/Qk -> Vj/Vk).
 *    - In Phase 2, stations that became ready in Phase 1 can begin execution
 *      immediately in the same cycle without artificial bubble latency.
 *    - In Phase 3, newly issuing instructions can reuse reservation stations
 *      freed in Phase 1, maximizing hardware reservation station utilization.
 * 
 * 2. DYNAMIC REGISTER RENAMING (WAR & WAW HAZARD ELIMINATION):
 *    - Write-After-Read (WAR / Anti-dependency):
 *      When an instruction issues, ready source operands are copied immediately
 *      into Vj/Vk. Once copied, the reservation station holds the value locally,
 *      so a younger instruction writing to the same source register cannot
 *      corrupt the older instruction's input data.
 *    - Write-After-Write (WAW / Output dependency):
 *      The Register Status Table (Qi) points to the latest issuing producer.
 *      When an older instruction completes, it only writes to the architectural
 *      register file if Qi still matches its own tag. If a younger instruction
 *      has already issued and updated Qi, the older result is forwarded to
 *      dependent reservation stations on the CDB, but is NOT written to the
 *      register file, preserving the correct program order value.
 * 
 * 3. CDB ARBITRATION & WAITING BUFFER:
 *    - Requirement 3 Arbitration Rule: When a Multiplier and Adder finish execution
 *      in the exact same cycle, the Multiplier wins CDB access first.
 *    - The Adder's result is placed into the `waiting_cdb_buffer` (RS_STATE_WAIT_BROADCAST)
 *      and broadcast on the CDB on the very next cycle without data loss or recomputation.
 * ============================================================================
 */

#include "tomasulo_sim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

int tomasulo_get_latency(OpType op) {
    switch (op) {
        case OP_ADD_D: return LATENCY_ADD;
        case OP_SUB_D: return LATENCY_SUB;
        case OP_MUL_D: return LATENCY_MUL;
        case OP_DIV_D: return LATENCY_DIV;
        default:       return 1;
    }
}

static ReservationStation* find_rs_by_tag(TomasuloSim* sim, Tag tag) {
    for (int i = 0; i < NUM_ADD_RS; i++) {
        if (sim->add_rs[i].tag == tag) return &sim->add_rs[i];
    }
    for (int i = 0; i < NUM_MUL_RS; i++) {
        if (sim->mul_rs[i].tag == tag) return &sim->mul_rs[i];
    }
    return NULL;
}

void tomasulo_init(TomasuloSim* sim, Instruction* insts, int count) {
    if (!sim) return;

    rst_init(&sim->rst);
    cdb_clear(&sim->cdb);

    sim->program = insts;
    sim->num_instructions = count;
    sim->pc = 0;
    sim->current_cycle = 0;
    sim->structural_stalls = 0;
    sim->disable_latency_invariant_check = false;

    sim->waiting_cdb_buffer.occupied = false;
    sim->waiting_cdb_buffer.tag = TAG_NONE;
    sim->waiting_cdb_buffer.result = 0.0;
    sim->waiting_cdb_buffer.inst_id = 0;

    for (int i = 0; i < NUM_ADD_RS; i++) {
        sim->add_rs[i].tag = TAG_ADD1 + i;
        sim->add_rs[i].busy = false;
        sim->add_rs[i].op = OP_NONE;
        sim->add_rs[i].qj = TAG_NONE;
        sim->add_rs[i].qk = TAG_NONE;
        sim->add_rs[i].vj = 0.0;
        sim->add_rs[i].vk = 0.0;
        sim->add_rs[i].inst_id = 0;
        sim->add_rs[i].issued_cycle = 0;
        sim->add_rs[i].cycles_remaining = 0;
        sim->add_rs[i].total_latency = 0;
        sim->add_rs[i].executing = false;
        sim->add_rs[i].computed_result = 0.0;
        sim->add_rs[i].state = RS_STATE_IDLE;
    }

    for (int i = 0; i < NUM_MUL_RS; i++) {
        sim->mul_rs[i].tag = TAG_MUL1 + i;
        sim->mul_rs[i].busy = false;
        sim->mul_rs[i].op = OP_NONE;
        sim->mul_rs[i].qj = TAG_NONE;
        sim->mul_rs[i].qk = TAG_NONE;
        sim->mul_rs[i].vj = 0.0;
        sim->mul_rs[i].vk = 0.0;
        sim->mul_rs[i].inst_id = 0;
        sim->mul_rs[i].issued_cycle = 0;
        sim->mul_rs[i].cycles_remaining = 0;
        sim->mul_rs[i].total_latency = 0;
        sim->mul_rs[i].executing = false;
        sim->mul_rs[i].computed_result = 0.0;
        sim->mul_rs[i].state = RS_STATE_IDLE;
    }
}

ReservationStation* tomasulo_find_free_rs(TomasuloSim* sim, OpType op) {
    if (!sim) return NULL;

    if (op == OP_ADD_D || op == OP_SUB_D) {
        for (int i = 0; i < NUM_ADD_RS; i++) {
            if (!sim->add_rs[i].busy) return &sim->add_rs[i];
        }
    } else if (op == OP_MUL_D || op == OP_DIV_D) {
        for (int i = 0; i < NUM_MUL_RS; i++) {
            if (!sim->mul_rs[i].busy) return &sim->mul_rs[i];
        }
    }
    return NULL;
}

void tomasulo_step_write_result(TomasuloSim* sim) {
    if (!sim) return;

    cdb_clear(&sim->cdb);

    // If waiting buffer holds a result from last cycle's collision, service it first
    if (sim->waiting_cdb_buffer.occupied) {
        Tag buf_tag = sim->waiting_cdb_buffer.tag;
        double buf_val = sim->waiting_cdb_buffer.result;
        int buf_inst_id = sim->waiting_cdb_buffer.inst_id;

        cdb_broadcast(&sim->cdb, buf_tag, buf_val, buf_inst_id);
        rst_on_cdb_broadcast(&sim->rst, buf_tag, buf_val);

        sim->waiting_cdb_buffer.occupied = false;
        sim->waiting_cdb_buffer.tag = TAG_NONE;
        sim->waiting_cdb_buffer.result = 0.0;
        sim->waiting_cdb_buffer.inst_id = 0;

        int inst_idx = buf_inst_id - 1;
        if (inst_idx >= 0 && inst_idx < sim->num_instructions) {
            sim->program[inst_idx].write_cdb_cycle = sim->current_cycle;
            sim->program[inst_idx].completed = true;
        }

        // Snooping RS
        for (int i = 0; i < NUM_ADD_RS; i++) {
            if (sim->add_rs[i].busy) {
                if (sim->add_rs[i].qj == buf_tag) { sim->add_rs[i].vj = buf_val; sim->add_rs[i].qj = TAG_NONE; }
                if (sim->add_rs[i].qk == buf_tag) { sim->add_rs[i].vk = buf_val; sim->add_rs[i].qk = TAG_NONE; }
            }
        }
        for (int i = 0; i < NUM_MUL_RS; i++) {
            if (sim->mul_rs[i].busy) {
                if (sim->mul_rs[i].qj == buf_tag) { sim->mul_rs[i].vj = buf_val; sim->mul_rs[i].qj = TAG_NONE; }
                if (sim->mul_rs[i].qk == buf_tag) { sim->mul_rs[i].vk = buf_val; sim->mul_rs[i].qk = TAG_NONE; }
            }
        }

        ReservationStation* rs = find_rs_by_tag(sim, buf_tag);
        if (rs != NULL) {
            rs->busy = false;
            rs->executing = false;
            rs->op = OP_NONE;
            rs->state = RS_STATE_IDLE;
        }
        return;
    }

    ReservationStation* ready_add = NULL;
    ReservationStation* ready_mul = NULL;

    for (int i = 0; i < NUM_ADD_RS; i++) {
        if (sim->add_rs[i].busy && sim->add_rs[i].executing && sim->add_rs[i].cycles_remaining == 0) {
            ready_add = &sim->add_rs[i];
            break;
        }
    }
    for (int i = 0; i < NUM_MUL_RS; i++) {
        if (sim->mul_rs[i].busy && sim->mul_rs[i].executing && sim->mul_rs[i].cycles_remaining == 0) {
            ready_mul = &sim->mul_rs[i];
            break;
        }
    }

    ReservationStation* winner = NULL;
    ReservationStation* loser = NULL;

    if (ready_add != NULL && ready_mul != NULL) {
        // SIMULTANEOUS COMPLETION CONFLICT!
        // Requirement 3: Multiplier wins arbitration over Adder
        winner = ready_mul;
        loser = ready_add;

        sim->cdb.contested = true;
        sim->cdb.winner_tag = winner->tag;
        sim->cdb.loser_tag = loser->tag;

        // Store loser in explicit waiting buffer
        sim->waiting_cdb_buffer.occupied = true;
        sim->waiting_cdb_buffer.tag = loser->tag;
        sim->waiting_cdb_buffer.result = loser->computed_result;
        sim->waiting_cdb_buffer.inst_id = loser->inst_id;

        loser->state = RS_STATE_WAIT_BROADCAST;
    } else if (ready_mul != NULL) {
        winner = ready_mul;
    } else if (ready_add != NULL) {
        winner = ready_add;
    }

    if (winner != NULL) {
        // LATENCY INVARIANT CHECK:
        if (!sim->disable_latency_invariant_check) {
            int elapsed = sim->current_cycle - winner->issued_cycle;
            if (elapsed < winner->total_latency) {
                fprintf(stderr, "LATENCY INVARIANT VIOLATION: Tag %s attempted broadcast at cycle %d, issued cycle %d (latency %d)\n",
                        rs_tag_to_str(winner->tag), sim->current_cycle, winner->issued_cycle, winner->total_latency);
                exit(EXIT_FAILURE);
            }
        }

        cdb_broadcast(&sim->cdb, winner->tag, winner->computed_result, winner->inst_id);
        rst_on_cdb_broadcast(&sim->rst, winner->tag, winner->computed_result);

        int inst_idx = winner->inst_id - 1;
        if (inst_idx >= 0 && inst_idx < sim->num_instructions) {
            sim->program[inst_idx].write_cdb_cycle = sim->current_cycle;
            sim->program[inst_idx].completed = true;
        }

        // Distributed Snooping across Reservation Stations
        for (int i = 0; i < NUM_ADD_RS; i++) {
            if (sim->add_rs[i].busy) {
                if (sim->add_rs[i].qj == winner->tag) { sim->add_rs[i].vj = winner->computed_result; sim->add_rs[i].qj = TAG_NONE; }
                if (sim->add_rs[i].qk == winner->tag) { sim->add_rs[i].vk = winner->computed_result; sim->add_rs[i].qk = TAG_NONE; }
            }
        }
        for (int i = 0; i < NUM_MUL_RS; i++) {
            if (sim->mul_rs[i].busy) {
                if (sim->mul_rs[i].qj == winner->tag) { sim->mul_rs[i].vj = winner->computed_result; sim->mul_rs[i].qj = TAG_NONE; }
                if (sim->mul_rs[i].qk == winner->tag) { sim->mul_rs[i].vk = winner->computed_result; sim->mul_rs[i].qk = TAG_NONE; }
            }
        }

        // Free broadcasting station
        winner->busy = false;
        winner->executing = false;
        winner->op = OP_NONE;
        winner->state = RS_STATE_IDLE;
    }
}

void tomasulo_step_execute(TomasuloSim* sim) {
    if (!sim) return;

    // Execute Adder functional units
    for (int i = 0; i < NUM_ADD_RS; i++) {
        if (sim->add_rs[i].busy && sim->add_rs[i].state != RS_STATE_WAIT_BROADCAST) {
            if (sim->add_rs[i].qj == TAG_NONE && sim->add_rs[i].qk == TAG_NONE) {
                if (!sim->add_rs[i].executing) {
                    sim->add_rs[i].executing = true;
                    sim->add_rs[i].state = RS_STATE_EXEC;
                    int inst_idx = sim->add_rs[i].inst_id - 1;
                    if (inst_idx >= 0 && inst_idx < sim->num_instructions) {
                        sim->program[inst_idx].exec_start_cycle = sim->current_cycle;
                    }
                }
                if (sim->add_rs[i].cycles_remaining > 0) {
                    sim->add_rs[i].cycles_remaining--;
                    if (sim->add_rs[i].cycles_remaining == 0) {
                        sim->add_rs[i].state = RS_STATE_DONE;
                        int inst_idx = sim->add_rs[i].inst_id - 1;
                        if (inst_idx >= 0 && inst_idx < sim->num_instructions) {
                            sim->program[inst_idx].exec_end_cycle = sim->current_cycle;
                        }
                        if (sim->add_rs[i].op == OP_ADD_D) sim->add_rs[i].computed_result = sim->add_rs[i].vj + sim->add_rs[i].vk;
                        else if (sim->add_rs[i].op == OP_SUB_D) sim->add_rs[i].computed_result = sim->add_rs[i].vj - sim->add_rs[i].vk;
                    }
                }
            } else {
                sim->add_rs[i].state = RS_STATE_WAIT;
            }
        }
    }

    // Execute Multiplier functional units
    for (int i = 0; i < NUM_MUL_RS; i++) {
        if (sim->mul_rs[i].busy && sim->mul_rs[i].state != RS_STATE_WAIT_BROADCAST) {
            if (sim->mul_rs[i].qj == TAG_NONE && sim->mul_rs[i].qk == TAG_NONE) {
                if (!sim->mul_rs[i].executing) {
                    sim->mul_rs[i].executing = true;
                    sim->mul_rs[i].state = RS_STATE_EXEC;
                    int inst_idx = sim->mul_rs[i].inst_id - 1;
                    if (inst_idx >= 0 && inst_idx < sim->num_instructions) {
                        sim->program[inst_idx].exec_start_cycle = sim->current_cycle;
                    }
                }
                if (sim->mul_rs[i].cycles_remaining > 0) {
                    sim->mul_rs[i].cycles_remaining--;
                    if (sim->mul_rs[i].cycles_remaining == 0) {
                        sim->mul_rs[i].state = RS_STATE_DONE;
                        int inst_idx = sim->mul_rs[i].inst_id - 1;
                        if (inst_idx >= 0 && inst_idx < sim->num_instructions) {
                            sim->program[inst_idx].exec_end_cycle = sim->current_cycle;
                        }
                        if (sim->mul_rs[i].op == OP_MUL_D) sim->mul_rs[i].computed_result = sim->mul_rs[i].vj * sim->mul_rs[i].vk;
                        else if (sim->mul_rs[i].op == OP_DIV_D) sim->mul_rs[i].computed_result = (sim->mul_rs[i].vk != 0.0) ? (sim->mul_rs[i].vj / sim->mul_rs[i].vk) : 0.0;
                    }
                }
            } else {
                sim->mul_rs[i].state = RS_STATE_WAIT;
            }
        }
    }
}

bool tomasulo_step_issue(TomasuloSim* sim) {
    if (!sim || sim->pc >= sim->num_instructions) return false;

    Instruction* inst = &sim->program[sim->pc];
    ReservationStation* rs = tomasulo_find_free_rs(sim, inst->op);

    if (rs == NULL) {
        // Requirement 1: Structural hazard stall reported (do not crash)
        sim->structural_stalls++;
        return false;
    }

    rs->busy = true;
    rs->op = inst->op;
    rs->inst_id = inst->id;
    rs->issued_cycle = sim->current_cycle;
    rs->total_latency = tomasulo_get_latency(inst->op);
    rs->cycles_remaining = rs->total_latency;
    rs->executing = false;

    // Operand 1 resolution
    if (sim->rst.status[inst->src1_reg].qi == TAG_NONE) {
        rs->vj = sim->rst.reg_file[inst->src1_reg];
        rs->qj = TAG_NONE;
    } else {
        rs->qj = sim->rst.status[inst->src1_reg].qi;
        rs->vj = 0.0;
    }

    // Operand 2 resolution
    if (sim->rst.status[inst->src2_reg].qi == TAG_NONE) {
        rs->vk = sim->rst.reg_file[inst->src2_reg];
        rs->qk = TAG_NONE;
    } else {
        rs->qk = sim->rst.status[inst->src2_reg].qi;
        rs->vk = 0.0;
    }

    // Dynamic Register Renaming
    rst_set_producer(&sim->rst, inst->dest_reg, rs->tag);

    if (rs->qj == TAG_NONE && rs->qk == TAG_NONE) {
        rs->state = RS_STATE_READY;
    } else {
        rs->state = RS_STATE_WAIT;
    }

    inst->issue_cycle = sim->current_cycle;
    sim->pc++;
    return true;
}

void tomasulo_step_cycle(TomasuloSim* sim) {
    if (!sim) return;
    sim->current_cycle++;

    tomasulo_step_write_result(sim);
    tomasulo_step_execute(sim);
    tomasulo_step_issue(sim);
}

bool tomasulo_is_complete(const TomasuloSim* sim) {
    if (!sim) return true;
    for (int i = 0; i < sim->num_instructions; i++) {
        if (!sim->program[i].completed) return false;
    }
    return true;
}

double tomasulo_get_ipc(const TomasuloSim* sim) {
    if (!sim || sim->current_cycle == 0) return 0.0;
    return (double)sim->num_instructions / (double)sim->current_cycle;
}

void tomasulo_print_state(const TomasuloSim* sim) {
    if (!sim) return;

    printf("\n========================================================================================\n");
    printf("                                     CYCLE %2d\n", sim->current_cycle);
    printf("========================================================================================\n");

    printf("\n[Instruction Status]\n");
    printf("%-4s | %-24s | %-6s | %-14s | %-12s\n", "ID", "Instruction", "Issue", "Exec Complete", "Write Result");
    printf("-----+--------------------------+--------+---------------+-------------\n");
    for (int i = 0; i < sim->num_instructions; i++) {
        char issue_str[32] = "--", exec_str[32] = "--", write_str[32] = "--";
        if (sim->program[i].issue_cycle > 0) snprintf(issue_str, sizeof(issue_str), "%d", sim->program[i].issue_cycle);
        if (sim->program[i].exec_end_cycle > 0) snprintf(exec_str, sizeof(exec_str), "%d..%d", sim->program[i].exec_start_cycle, sim->program[i].exec_end_cycle);
        else if (sim->program[i].exec_start_cycle > 0) snprintf(exec_str, sizeof(exec_str), "%d..exec", sim->program[i].exec_start_cycle);
        if (sim->program[i].write_cdb_cycle > 0) snprintf(write_str, sizeof(write_str), "%d", sim->program[i].write_cdb_cycle);

        printf("%-4d | %-24s | %-6s | %-14s | %-12s\n",
               sim->program[i].id, sim->program[i].text, issue_str, exec_str, write_str);
    }

    printf("\n[Reservation Stations (3 Add/Sub, 3 Mul/Div)]\n");
    printf("%-5s | %-4s | %-5s | %-7s | %-7s | %-5s | %-5s | %-5s | %-8s\n",
           "Tag", "Busy", "Op", "Vj", "Vk", "Qj", "Qk", "Rem", "State");
    printf("------+------+-------+---------+---------+-------+-------+-------+----------\n");

    for (int i = 0; i < NUM_ADD_RS; i++) {
        char vj_str[16] = "--", vk_str[16] = "--";
        if (sim->add_rs[i].busy) {
            if (sim->add_rs[i].qj == TAG_NONE) snprintf(vj_str, sizeof(vj_str), "%.1f", sim->add_rs[i].vj);
            if (sim->add_rs[i].qk == TAG_NONE) snprintf(vk_str, sizeof(vk_str), "%.1f", sim->add_rs[i].vk);
        }
        const char* state_str = "IDLE";
        switch (sim->add_rs[i].state) {
            case RS_STATE_WAIT:           state_str = "WAIT"; break;
            case RS_STATE_READY:          state_str = "READY"; break;
            case RS_STATE_EXEC:           state_str = "EXEC"; break;
            case RS_STATE_DONE:           state_str = "DONE"; break;
            case RS_STATE_WAIT_BROADCAST: state_str = "W_CDB"; break;
            default:                      state_str = "IDLE"; break;
        }
        printf("%-5s | %-4s | %-5s | %-7s | %-7s | %-5s | %-5s | %-5d | %-8s\n",
               rs_tag_to_str(sim->add_rs[i].tag),
               sim->add_rs[i].busy ? "YES" : "NO",
               sim->add_rs[i].busy ? rs_op_to_str(sim->add_rs[i].op) : "--",
               vj_str, vk_str,
               rs_tag_to_str(sim->add_rs[i].qj),
               rs_tag_to_str(sim->add_rs[i].qk),
               sim->add_rs[i].cycles_remaining,
               state_str);
    }

    for (int i = 0; i < NUM_MUL_RS; i++) {
        char vj_str[16] = "--", vk_str[16] = "--";
        if (sim->mul_rs[i].busy) {
            if (sim->mul_rs[i].qj == TAG_NONE) snprintf(vj_str, sizeof(vj_str), "%.1f", sim->mul_rs[i].vj);
            if (sim->mul_rs[i].qk == TAG_NONE) snprintf(vk_str, sizeof(vk_str), "%.1f", sim->mul_rs[i].vk);
        }
        const char* state_str = "IDLE";
        switch (sim->mul_rs[i].state) {
            case RS_STATE_WAIT:           state_str = "WAIT"; break;
            case RS_STATE_READY:          state_str = "READY"; break;
            case RS_STATE_EXEC:           state_str = "EXEC"; break;
            case RS_STATE_DONE:           state_str = "DONE"; break;
            case RS_STATE_WAIT_BROADCAST: state_str = "W_CDB"; break;
            default:                      state_str = "IDLE"; break;
        }
        printf("%-5s | %-4s | %-5s | %-7s | %-7s | %-5s | %-5s | %-5d | %-8s\n",
               rs_tag_to_str(sim->mul_rs[i].tag),
               sim->mul_rs[i].busy ? "YES" : "NO",
               sim->mul_rs[i].busy ? rs_op_to_str(sim->mul_rs[i].op) : "--",
               vj_str, vk_str,
               rs_tag_to_str(sim->mul_rs[i].qj),
               rs_tag_to_str(sim->mul_rs[i].qk),
               sim->mul_rs[i].cycles_remaining,
               state_str);
    }

    printf("\n[Common Data Bus (CDB)]\n");
    if (sim->cdb.contested) {
        printf("ARBITRATION CONFLICT: %s and %s completed simultaneously!\n",
               rs_tag_to_str(sim->cdb.winner_tag), rs_tag_to_str(sim->cdb.loser_tag));
        printf("  -> MULTIPLIER PRIORITY: %s WON broadcast on CDB.\n", rs_tag_to_str(sim->cdb.winner_tag));
        printf("  -> WAITING BUFFER: %s HELD in RS_STATE_WAIT_BROADCAST for next cycle.\n",
               rs_tag_to_str(sim->cdb.loser_tag));
    }
    if (sim->cdb.valid) {
        printf("BROADCAST -> Producer: %s, Value: %.2f (Inst #%d)\n",
               rs_tag_to_str(sim->cdb.tag), sim->cdb.value, sim->cdb.inst_id);
    } else {
        printf("INACTIVE (No broadcast this cycle)\n");
    }

    printf("\n[Register Status (Pending Producers)]\n");
    bool any_pending = false;
    for (int r = 0; r < NUM_ARCH_REGISTERS; r++) {
        if (sim->rst.status[r].qi != TAG_NONE) {
            printf("F%-2d: Qi = %-5s (Current RegFile Value = %.2f)\n", 
                   r, rs_tag_to_str(sim->rst.status[r].qi), sim->rst.reg_file[r]);
            any_pending = true;
        }
    }
    if (!any_pending) {
        printf("All architectural registers are resolved and valid in Register File.\n");
    }
}
