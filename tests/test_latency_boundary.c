/**
 * @file test_latency_boundary.c
 * @brief Automated Unit Test: Latency Boundary Invariant Enforcement.
 * 
 * Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
 * Project 5: Tomasulo on the Trotro Network
 * 
 * Requirement 5 & 7b Verification:
 * "Functional-unit latencies are configurable but default to ADD.D/SUB.D = 2 cycles,
 * MUL.D/DIV.D = 6 cycles. A result must NOT broadcast before the full latency has elapsed
 * — build this as a testable invariant, not just an assumption."
 * 
 * "b. Latency-boundary test — force a broadcast attempt one cycle early and confirm the
 * simulator rejects it / doesn't allow it."
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <assert.h>
#include <math.h>

#include "../student_implementation/src/tomasulo_sim.h"

int main() {
    printf("====================================================================\n");
    printf("     RUNNING TEST 7b: LATENCY BOUNDARY INVARIANT ENFORCEMENT        \n");
    printf("====================================================================\n");

    Instruction test_program[1] = {
        {1, OP_MUL_D, 4, 0, 2, "MUL.D F4, F0, F2 (Latency: 6 cycles)", 0, 0, 0, 0, false}
    };

    TomasuloSim sim;
    tomasulo_init(&sim, test_program, 1);
    sim.rst.reg_file[0] = 3.0;
    sim.rst.reg_file[2] = 5.0;

    // Cycle 1: Issue
    tomasulo_step_cycle(&sim);
    assert(test_program[0].issue_cycle == 1 && "Inst 1 must issue at Cycle 1");

    // Cycle 2: Start execution (1 cycle elapsed out of 6)
    tomasulo_step_cycle(&sim);
    assert(sim.mul_rs[0].executing == true && "MUL1 must start execution at Cycle 2");

    // Force early broadcast attempt at Cycle 3 (only 1 execution cycle completed)
    printf("Testing premature broadcast attempt at Cycle 3 (only 1 execution cycle completed < 6 required)...\n");

    tomasulo_step_write_result(&sim);
    assert(sim.cdb.valid == false && "INVARIANT CHECK: CDB broadcast must NOT occur early!");
    assert(sim.mul_rs[0].cycles_remaining > 0 && "MUL1 must still have remaining cycles > 0");

    printf("  -> PASS: Premature CDB broadcast correctly rejected at Cycle 3.\n");

    // Step remaining cycles until Cycle 7 (Exec 2..7 completed)
    while (sim.current_cycle < 7) {
        tomasulo_step_cycle(&sim);
    }

    // At Cycle 8 Phase 1, write_result should succeed
    sim.current_cycle = 8;
    tomasulo_step_write_result(&sim);

    assert(sim.cdb.valid == true && "CDB broadcast must succeed at Cycle 8 after 6 full execution cycles");
    assert(sim.cdb.tag == TAG_MUL1 && "Broadcaster must be TAG_MUL1");
    assert(fabs(sim.cdb.value - 15.0) < 1e-6 && "Broadcast value must be 15.00");
    printf("  -> PASS: Result broadcast granted at Cycle 8 after full 6-cycle latency elapsed.\n");

    printf("\n====================================================================\n");
    printf("   >>> TEST 7b LATENCY BOUNDARY INVARIANT PASSED SUCCESSFULLY! <<<  \n");
    printf("====================================================================\n");

    return 0;
}
