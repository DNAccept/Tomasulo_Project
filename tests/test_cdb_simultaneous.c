/**
 * @file test_cdb_simultaneous.c
 * @brief Unit Test: Simultaneous Functional Unit Completion & CDB Arbitration.
 * 
 * Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
 * Project 5: Tomasulo on the Trotro Network
 * 
 * Requirement 3 & 7c Verification:
 * "Arbitration rule for simultaneous completions: if both a multiplier and an adder finish 
 * in the same cycle, the MULTIPLIER broadcasts first; the adder's result is held in a 
 * "waiting to broadcast" buffer (not discarded, not recomputed) and broadcasts the very 
 * next cycle. Implement and log this buffer state explicitly in the trace output."
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <assert.h>
#include <math.h>

#include "../student_implementation/src/tomasulo_sim.h"

int main() {
    printf("====================================================================\n");
    printf("   TEST 7c: Simultaneous FU Completion and CDB Arbitration         \n");
    printf("====================================================================\n");

    Instruction test_program[2] = {
        {1, OP_MUL_D, 10, 0, 2, "MUL.D F10, F0, F2 (Latency: 6 cycles)", 0, 0, 0, 0, false}, // Issue C1, Exec C2..C7, Write C8
        {2, OP_ADD_D, 4,  6, 8, "ADD.D F4, F6, F8  (Latency: 2 cycles)", 0, 0, 0, 0, false}  // Issue C5, Exec C6..C7, Write C9 (Buffered)
    };

    TomasuloSim sim;
    tomasulo_init(&sim, test_program, 2);

    sim.rst.reg_file[0] = 3.0; // F0 = 3.0
    sim.rst.reg_file[2] = 4.0; // F2 = 4.0 (3.0 * 4.0 = 12.0)
    sim.rst.reg_file[6] = 5.0; // F6 = 5.0
    sim.rst.reg_file[8] = 7.0; // F8 = 7.0 (5.0 + 7.0 = 12.0)

    printf("[Setup]\n");
    printf("  Inst 1: MUL.D F10, F0, F2 (Latency: 6, Issued C1 -> Exec C2..C7)\n");
    printf("  Inst 2: ADD.D F4,  F6, F8 (Latency: 2, Issued C5 -> Exec C6..C7)\n");
    printf("  Expected Collision at Cycle 7!\n\n");

    for (int cycle = 1; cycle <= 10; cycle++) {
        sim.current_cycle = cycle;

        // Phase 1: Write Result / CDB
        tomasulo_step_write_result(&sim);

        if (cycle == 8) {
            // Cycle 8: MUL.D wins arbitration, ADD.D is buffered in RS_STATE_WAIT_BROADCAST
            printf("[ASSERT @ Cycle 8] Checking CDB arbitration...\n");
            assert(sim.cdb.valid == true && "CDB should broadcast on cycle 8");
            assert(sim.cdb.tag == TAG_MUL1 && "MULTIPLIER (MUL1) must win arbitration over Adder!");
            assert(fabs(sim.cdb.value - 12.0) < 1e-6 && "MUL1 broadcast value must be 12.00");

            // Check Adder buffer state
            assert(sim.waiting_cdb_buffer.occupied == true && "Adder result MUST be stored in waiting_cdb_buffer!");
            assert(sim.waiting_cdb_buffer.tag == TAG_ADD1 && "Buffered tag must be TAG_ADD1");
            assert(fabs(sim.waiting_cdb_buffer.result - 12.0) < 1e-6 && "Buffered result must be 12.00");
            assert(sim.add_rs[0].state == RS_STATE_WAIT_BROADCAST && "ADD1 state must be RS_STATE_WAIT_BROADCAST");

            printf("  -> PASS: MUL1 won arbitration at Cycle 8. ADD1 held in waiting_cdb_buffer (RS_STATE_WAIT_BROADCAST).\n");
        }

        if (cycle == 9) {
            // Cycle 9: ADD.D broadcasts from buffer
            printf("[ASSERT @ Cycle 9] Checking buffered Adder CDB broadcast...\n");
            assert(sim.cdb.valid == true && "CDB should broadcast buffered result at cycle 9");
            assert(sim.cdb.tag == TAG_ADD1 && "Broadcaster must be buffered TAG_ADD1");
            assert(fabs(sim.cdb.value - 12.0) < 1e-6 && "ADD1 broadcast value must be 12.00");
            assert(sim.waiting_cdb_buffer.occupied == false && "waiting_cdb_buffer must be cleared after broadcast");

            printf("  -> PASS: ADD1 broadcast buffered 12.00 at Cycle 9 without data loss.\n");
        }

        // Phase 2: Execute
        tomasulo_step_execute(&sim);

        // Phase 3: Issue
        if (cycle == 1) {
            tomasulo_step_issue(&sim); // Issue Inst 1 (MUL.D)
            assert(test_program[0].issue_cycle == 1 && "Inst 1 must issue at Cycle 1");
        }
        if (cycle == 5) {
            tomasulo_step_issue(&sim); // Issue Inst 2 (ADD.D)
            assert(test_program[1].issue_cycle == 5 && "Inst 2 must issue at Cycle 5");
        }
    }

    printf("\n[Validation Checks]\n");
    assert(test_program[0].write_cdb_cycle == 8 && "MUL.D write cycle must be 8");
    assert(test_program[1].write_cdb_cycle == 9 && "ADD.D write cycle must be 9");
    assert(fabs(sim.rst.reg_file[10] - 12.0) < 1e-6 && "F10 final value must be 12.00");
    assert(fabs(sim.rst.reg_file[4] - 12.0) < 1e-6 && "F4 final value must be 12.00");

    printf("\n====================================================================\n");
    printf("   >>> TEST 7c SIMULTANEOUS CDB ARBITRATION PASSED SUCCESSFULLY! <<<\n");
    printf("====================================================================\n");

    return 0;
}
