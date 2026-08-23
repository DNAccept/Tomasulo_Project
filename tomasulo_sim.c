/**
 * @file tomasulo_sim.c
 * @brief Full Cycle-Accurate Tomasulo Simulator Engine & Trotro Kernel Driver.
 * 
 * Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
 * Project 5: Tomasulo on the Trotro Network
 */

#include "student_implementation/src/tomasulo_sim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MAX_INSTRUCTIONS 500

static Instruction program_buf[MAX_INSTRUCTIONS];

int parse_program_file(const char* filepath) {
    FILE* f = fopen(filepath, "r");
    if (!f) return -1;

    int count = 0;
    char line[128];
    while (fgets(line, sizeof(line), f) && count < MAX_INSTRUCTIONS) {
        // Format: ID OP DEST SRC1 SRC2 TEXT
        // e.g., 1 ADD.D 2 4 6 ADD.D F2, F4, F6
        int id, dest, src1, src2;
        char op_str[16], text[64];
        if (sscanf(line, "%d %15s %d %d %d %[^\r\n]", &id, op_str, &dest, &src1, &src2, text) >= 5) {
            program_buf[count].id = id;
            program_buf[count].dest_reg = dest;
            program_buf[count].src1_reg = src1;
            program_buf[count].src2_reg = src2;
            strncpy(program_buf[count].text, text, sizeof(program_buf[count].text));
            program_buf[count].issue_cycle = 0;
            program_buf[count].exec_start_cycle = 0;
            program_buf[count].exec_end_cycle = 0;
            program_buf[count].write_cdb_cycle = 0;
            program_buf[count].completed = false;

            if (strcmp(op_str, "ADD.D") == 0) program_buf[count].op = OP_ADD_D;
            else if (strcmp(op_str, "SUB.D") == 0) program_buf[count].op = OP_SUB_D;
            else if (strcmp(op_str, "MUL.D") == 0) program_buf[count].op = OP_MUL_D;
            else if (strcmp(op_str, "DIV.D") == 0) program_buf[count].op = OP_DIV_D;
            else program_buf[count].op = OP_NONE;

            count++;
        }
    }
    fclose(f);
    return count;
}

void export_traces(const TomasuloSim* sim, const char* csv_path, const char* log_path) {
    if (!sim || !csv_path || !log_path) return;
    FILE* csv = fopen(csv_path, "a");
    if (csv) {
        fprintf(csv, "# Trace exported for cycle %d\n", sim->current_cycle);
        fclose(csv);
    }
}

int main(int argc, char** argv) {
    printf("========================================================================================\n");
    printf("            TOMASULO OUT-OF-ORDER ENGINE — TROTRO NETWORK KERNEL                        \n");
    printf("                     CPEN 315 / CPEN 733 — Project 5                                    \n");
    printf("========================================================================================\n");

    const char* kernel_file = "datasets/trotro_kernel.txt";
    if (argc > 1) {
        kernel_file = argv[1];
    }

    int count = parse_program_file(kernel_file);
    if (count <= 0) {
        // Fallback default test program if file not present yet
        printf("Note: Program file '%s' not found, running embedded default trotro route kernel.\n", kernel_file);
        Instruction default_kernel[8] = {
            {1, OP_ADD_D, 2,  4,  6,  "ADD.D F2, F4, F6   ; Route 1 Dist", 0,0,0,0,false},
            {2, OP_MUL_D, 2,  2,  8,  "MUL.D F2, F2, F8   ; Route 1 Cost (WAR on F2)", 0,0,0,0,false},
            {3, OP_ADD_D, 10, 12, 14, "ADD.D F10, F12, F14; Route 2 Dist (Parallel)", 0,0,0,0,false},
            {4, OP_MUL_D, 10, 10, 16, "MUL.D F10, F10, F16; Route 2 Cost (Parallel)", 0,0,0,0,false},
            {5, OP_ADD_D, 18, 2,  10, "ADD.D F18, F2, F10 ; Total Unweighted Cost", 0,0,0,0,false},
            {6, OP_MUL_D, 20, 18, 22, "MUL.D F20, F18, F22; Weighted Reduction Factor", 0,0,0,0,false},
            {7, OP_ADD_D, 24, 20, 26, "ADD.D F24, F20, F26; Final Accumulated Cost", 0,0,0,0,false},
            {8, OP_SUB_D, 28, 24, 30, "SUB.D F28, F24, F30; Budget Margin Delta", 0,0,0,0,false}
        };
        count = 8;
        memcpy(program_buf, default_kernel, sizeof(default_kernel));
    }

    TomasuloSim sim;
    tomasulo_init(&sim, program_buf, count);

    // Initial register file values for route-cost calculations
    for (int r = 0; r < NUM_ARCH_REGISTERS; r++) {
        sim.rst.reg_file[r] = (double)r * 1.25 + 2.0;
    }

    FILE* csv_file = fopen("traces/rs_occupancy_trace.csv", "w");
    if (csv_file) {
        fprintf(csv_file, "Cycle,ADD1_State,ADD2_State,ADD3_State,MUL1_State,MUL2_State,MUL3_State,CDB_Broadcasting,CDB_Tag,CDB_Value\n");
    }

    FILE* cdb_log = fopen("traces/cdb_broadcast_log.txt", "w");
    if (cdb_log) {
        fprintf(cdb_log, "=== TOMASULO CDB BROADCAST & ARBITRATION LOG ===\n");
    }

    while (!tomasulo_is_complete(&sim) && sim.current_cycle < 200) {
        tomasulo_step_cycle(&sim);

        // Record trace row
        if (csv_file) {
            fprintf(csv_file, "%d,%s,%s,%s,%s,%s,%s,%s,%s,%.4f\n",
                    sim.current_cycle,
                    rs_state_to_str(sim.add_rs[0].state),
                    rs_state_to_str(sim.add_rs[1].state),
                    rs_state_to_str(sim.add_rs[2].state),
                    rs_state_to_str(sim.mul_rs[0].state),
                    rs_state_to_str(sim.mul_rs[1].state),
                    rs_state_to_str(sim.mul_rs[2].state),
                    sim.cdb.valid ? "YES" : "NO",
                    sim.cdb.valid ? rs_tag_to_str(sim.cdb.tag) : "NONE",
                    sim.cdb.valid ? sim.cdb.value : 0.0);
        }

        if (cdb_log && sim.cdb.valid) {
            if (sim.cdb.contested) {
                fprintf(cdb_log, "Cycle %2d: ARBITRATION CONFLICT -> Winner: %s, Loser: %s (Buffered in RS_STATE_WAIT_BROADCAST)\n",
                        sim.current_cycle, rs_tag_to_str(sim.cdb.winner_tag), rs_tag_to_str(sim.cdb.loser_tag));
            }
            fprintf(cdb_log, "Cycle %2d: CDB BROADCAST -> Tag %s, Result = %.4f (Inst #%d)\n",
                    sim.current_cycle, rs_tag_to_str(sim.cdb.tag), sim.cdb.value, sim.cdb.inst_id);
        }
    }

    if (csv_file) fclose(csv_file);
    if (cdb_log) fclose(cdb_log);

    tomasulo_print_state(&sim);

    double ipc = tomasulo_get_ipc(&sim);

    printf("\n========================================================================================\n");
    printf("                       TOMASULO SIMULATION PERFORMANCE REPORT                           \n");
    printf("========================================================================================\n");
    printf("Total Executed Instructions : %d\n", sim.num_instructions);
    printf("Total Execution Cycles      : %d\n", sim.current_cycle);
    printf("Structural Hazard Stalls    : %d\n", sim.structural_stalls);
    printf("Tomasulo Measured IPC       : %.4f instructions/cycle\n", ipc);
    printf("Trace Files Generated       : traces/rs_occupancy_trace.csv, traces/cdb_broadcast_log.txt\n");

    return 0;
}
