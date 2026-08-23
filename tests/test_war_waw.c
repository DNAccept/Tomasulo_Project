/**
 * @file test_war_waw.c
 * @brief Automated Unit Test: WAR and WAW Hazard Elimination Validation.
 * 
 * Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
 * Project 5: Tomasulo on the Trotro Network (Week 2 Milestone)
 * 
 * Test Program:
 *   Inst 1: ADD.D F2, F4, F6   (F4=4.0, F6=2.0 -> F2=6.0)
 *   Inst 2: MUL.D F2, F2, F8   (F8=3.0 -> F2 = 6.0 * 3.0 = 18.0)
 * 
 * Verification Invariants & Assertions:
 *   1. Inst 2 (MUL.D) must issue into its own reservation station (MUL1) before
 *      Inst 1 (ADD.D) completes and broadcasts on the CDB (Issue Cycle 2 < Write Cycle 4).
 *   2. Inst 2 must NOT stall on issue waiting for F2 to be written into the register file.
 *   3. At Cycle 4, when ADD.D broadcasts on the CDB, MUL1 snoops the bus, captures Vj=6.0,
 *      and clears Qj to TAG_NONE.
 *   4. The Register Status Table for F2 must NOT be cleared by ADD.D on Cycle 4 because
 *      MUL.D has already renamed F2 to TAG_MUL1 (WAW hazard elimination).
 *   5. On Cycle 10, MUL.D broadcasts 18.00 on the CDB, updating F2 to 18.00.
 *   6. Numerical correctness: fabs(reg_file[2] - 18.00) < 1e-6.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <assert.h>
#include <math.h>

#ifndef TOMASULO_TEST_RUNNER
#define TOMASULO_TEST_RUNNER
#endif
#include "../student_implementation/src/tomasulo_sim.h"

int main() {
    printf("====================================================================\n");
    printf("     RUNNING AUTOMATED TEST: WAR & WAW HAZARD ELIMINATION           \n");
    printf("====================================================================\n");

    Instruction test_program[2] = {
        {1, OP_ADD_D, 2, 4, 6, "ADD.D F2, F4, F6", 0, 0, 0, 0, false},
        {2, OP_MUL_D, 2, 2, 8, "MUL.D F2, F2, F8", 0, 0, 0, 0, false}
    };

    TomasuloSim sim;
    tomasulo_init(&sim, test_program, 2);

    // Initial register file values
    sim.rst.reg_file[4] = 4.0;
    sim.rst.reg_file[6] = 2.0;
    sim.rst.reg_file[8] = 3.0;
    sim.rst.reg_file[2] = 0.0;

    // Track cycle-by-cycle assertions
    int cycle = 0;
    while (!tomasulo_is_complete(&sim) && cycle < 20) {
        cycle++;
        sim.current_cycle = cycle;

        // Phase 1: Write Result / CDB
        tomasulo_step_write_result(&sim);

        if (cycle == 4) {
            // Check CDB broadcast from ADD1
            printf("[ASSERT @ Cycle 4 - Phase 1] Checking CDB broadcast and snooping...\n");
            assert(sim.cdb.valid == true && "CDB should broadcast on cycle 4 for ADD.D");
            assert(sim.cdb.tag == TAG_ADD1 && "Broadcaster should be TAG_ADD1");
            assert(fabs(sim.cdb.value - 6.0) < 1e-6 && "Broadcast value should be 6.00");

            // Check that MUL1 captured Vj=6.0 and cleared Qj
            assert(sim.mul_rs[0].qj == TAG_NONE && "MUL1 Qj must be cleared to TAG_NONE after CDB snoop");
            assert(fabs(sim.mul_rs[0].vj - 6.0) < 1e-6 && "MUL1 Vj must capture forwarded 6.00");
            assert(sim.mul_rs[0].qk == TAG_NONE && "MUL1 Qk must remain TAG_NONE");
            assert(fabs(sim.mul_rs[0].vk - 3.0) < 1e-6 && "MUL1 Vk must hold 3.00");

            // Check WAW protection in Register Status Table:
            // F2's Qi MUST STILL point to MUL1, NOT be reset to TAG_NONE by ADD.D!
            assert(sim.rst.status[2].qi == TAG_MUL1 && "WAW CHECK: reg_status[F2].qi must remain TAG_MUL1!");
            printf("  -> PASS: MUL1 captured Vj=6.0, Qj cleared, F2 status remained TAG_MUL1 (WAW preserved).\n");
        }

        if (cycle == 10) {
            printf("[ASSERT @ Cycle 10 - Phase 1] Checking CDB broadcast from MUL1...\n");
            assert(sim.cdb.valid == true && "CDB should broadcast on cycle 10 for MUL.D");
            assert(sim.cdb.tag == TAG_MUL1 && "Broadcaster should be TAG_MUL1");
            assert(fabs(sim.cdb.value - 18.0) < 1e-6 && "Broadcast value should be 18.00");
            assert(sim.rst.status[2].qi == TAG_NONE && "reg_status[F2].qi must be TAG_NONE after MUL1 write");
            assert(fabs(sim.rst.reg_file[2] - 18.0) < 1e-6 && "reg_file[F2] must be updated to 18.00");
            printf("  -> PASS: MUL1 broadcast 18.00, reg_file[F2] correctly updated to 18.00.\n");
        }

        // Phase 2: Execute
        tomasulo_step_execute(&sim);

        if (cycle == 4) {
            // MUL1 starts execution immediately on cycle 4
            assert(sim.mul_rs[0].executing == true && "MUL1 must start execution on Cycle 4");
            assert(test_program[1].exec_start_cycle == 4 && "MUL.D exec_start_cycle must be 4");
        }

        // Phase 3: Issue
        tomasulo_step_issue(&sim);

        if (cycle == 1) {
            assert(test_program[0].issue_cycle == 1 && "Inst 1 must issue at Cycle 1");
            assert(sim.rst.status[2].qi == TAG_ADD1 && "reg_status[F2].qi must be TAG_ADD1 after Inst 1 issue");
        }

        if (cycle == 2) {
            assert(test_program[1].issue_cycle == 2 && "Inst 2 must issue at Cycle 2");
            assert(sim.mul_rs[0].busy == true && "MUL1 must be allocated for Inst 2");
            assert(sim.mul_rs[0].qj == TAG_ADD1 && "MUL1 Qj must tag-bind to TAG_ADD1");
            assert(sim.rst.status[2].qi == TAG_MUL1 && "reg_status[F2].qi must be renamed to TAG_MUL1");
            printf("[ASSERT @ Cycle 2] Inst 2 issued into MUL1 with Qj=ADD1, destination renamed to MUL1.\n");
        }
    }

    // High-level milestone assertions
    printf("\n[FINAL POST-SIMULATION VERIFICATION]\n");

    // Assertion 1: MUL.D issued before ADD.D write-result cycle
    printf("  1. Checking issue timing: Inst 2 Issue (%d) < Inst 1 Write Result (%d)... ",
           test_program[1].issue_cycle, test_program[0].write_cdb_cycle);
    assert(test_program[1].issue_cycle < test_program[0].write_cdb_cycle);
    printf("PASS\n");

    // Assertion 2: Execution ranges
    printf("  2. Checking pipeline timing: ADD.D (Issue %d, Exec %d..%d, Write %d)... ",
           test_program[0].issue_cycle, test_program[0].exec_start_cycle,
           test_program[0].exec_end_cycle, test_program[0].write_cdb_cycle);
    assert(test_program[0].issue_cycle == 1 && test_program[0].exec_start_cycle == 2 &&
           test_program[0].exec_end_cycle == 3 && test_program[0].write_cdb_cycle == 4);
    printf("PASS\n");

    printf("  3. Checking pipeline timing: MUL.D (Issue %d, Exec %d..%d, Write %d)... ",
           test_program[1].issue_cycle, test_program[1].exec_start_cycle,
           test_program[1].exec_end_cycle, test_program[1].write_cdb_cycle);
    assert(test_program[1].issue_cycle == 2 && test_program[1].exec_start_cycle == 4 &&
           test_program[1].exec_end_cycle == 9 && test_program[1].write_cdb_cycle == 10);
    printf("PASS\n");

    // Assertion 3: Final numerical result
    printf("  4. Checking numerical correctness: F2 = %.2f (expected 18.00)... ", sim.rst.reg_file[2]);
    assert(fabs(sim.rst.reg_file[2] - 18.0) < 1e-6);
    printf("PASS\n");

    printf("\n====================================================================\n");
    printf("   >>> ALL WEEK 2 WAR/WAW AUTOMATED TESTS PASSED SUCCESSFULLY! <<<  \n");
    printf("====================================================================\n");

    return 0;
}
