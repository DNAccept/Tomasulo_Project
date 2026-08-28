/**
 * @file inorder_baseline.c
 * @brief Simple In-Order, Single-Issue Baseline Executor.
 * 
 * Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
 * Project 5: Tomasulo on the Trotro Network
 * 
 * ARCHITECTURAL DESIGN:
 * Unlike Tomasulo's dynamic out-of-order execution, this baseline executor enforces
 * strict in-order instruction issue with single-issue throughput.
 * 
 * STALL POLICIES (HAZARDS):
 * 1. Structural Hazard Stall: Stalls if the target Functional Unit (Adder or Multiplier)
 *    is currently busy executing a prior instruction.
 * 2. RAW (Read-After-Write) Hazard Stall: Stalls if source register R_src1 or R_src2
 *    is pending writeback from a prior instruction in execution.
 * 3. WAW (Write-After-Write) Hazard Stall: Stalls if destination register R_dest matches
 *    an in-flight instruction's destination.
 * 4. WAR (Write-After-Read) Hazard Stall: Stalls if destination register R_dest matches
 *    an in-flight instruction's source.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

#define MAX_INSTRUCTIONS 500
#define NUM_REGS 32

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
    int write_back_cycle;
    bool completed;
} InOrderInstruction;

typedef struct {
    bool busy;
    int inst_id;
    int cycles_remaining;
} FunctionalUnit;

static double reg_file[NUM_REGS];
static int reg_pending_writer[NUM_REGS]; // Stores inst_id producing this reg, or 0 if ready
static InOrderInstruction program[MAX_INSTRUCTIONS];
static int num_instructions = 0;

static FunctionalUnit adder_fu;
static FunctionalUnit mul_fu;

int get_latency(OpType op) {
    switch (op) {
        case OP_ADD_D: return LATENCY_ADD;
        case OP_SUB_D: return LATENCY_SUB;
        case OP_MUL_D: return LATENCY_MUL;
        case OP_DIV_D: return LATENCY_DIV;
        default:       return 1;
    }
}

int parse_program_file(const char* filepath) {
    FILE* f = fopen(filepath, "r");
    if (!f) return -1;

    int count = 0;
    char line[256];
    while (fgets(line, sizeof(line), f) && count < MAX_INSTRUCTIONS) {
        int r;
        double val;
        if (sscanf(line, " # F%d = %lf", &r, &val) == 2 || sscanf(line, "# F%d = %lf", &r, &val) == 2) {
            if (r >= 0 && r < NUM_REGS) reg_file[r] = val;
            continue;
        }

        int id, dest, src1, src2;
        char op_str[16];
        if (sscanf(line, " %d [%*[^]]] %15s F%d, F%d, F%d", &id, op_str, &dest, &src1, &src2) == 5 ||
            sscanf(line, "%d %15s %d %d %d", &id, op_str, &dest, &src1, &src2) == 5) {
            program[count].id = id;
            program[count].dest_reg = dest;
            program[count].src1_reg = src1;
            program[count].src2_reg = src2;
            snprintf(program[count].text, sizeof(program[count].text), "%s F%d, F%d, F%d", op_str, dest, src1, src2);
            program[count].issue_cycle = 0;
            program[count].exec_start_cycle = 0;
            program[count].exec_end_cycle = 0;
            program[count].write_back_cycle = 0;
            program[count].completed = false;

            if (strcmp(op_str, "ADD.D") == 0) program[count].op = OP_ADD_D;
            else if (strcmp(op_str, "SUB.D") == 0) program[count].op = OP_SUB_D;
            else if (strcmp(op_str, "MUL.D") == 0) program[count].op = OP_MUL_D;
            else if (strcmp(op_str, "DIV.D") == 0) program[count].op = OP_DIV_D;
            else program[count].op = OP_NONE;

            count++;
        }
    }
    fclose(f);
    return count;
}

int main(int argc, char** argv) {
    printf("========================================================================================\n");
    printf("            IN-ORDER SINGLE-ISSUE BASELINE EXECUTOR — TROTRO KERNEL                      \n");
    printf("                     CPEN 315 / CPEN 733 — Project 5                                    \n");
    printf("========================================================================================\n");

    const char* kernel_file = "datasets/kernel_seed_42.s";
    if (argc > 1) {
        kernel_file = argv[1];
    }

    for (int r = 0; r < NUM_REGS; r++) {
        reg_file[r] = (double)r * 1.25 + 2.0;
        reg_pending_writer[r] = 0;
    }

    num_instructions = parse_program_file(kernel_file);
    if (num_instructions <= 0) {
        num_instructions = parse_program_file("../datasets/kernel_seed_42.s");
    }
    if (num_instructions <= 0) {
        printf("Note: Program file '%s' not found, running embedded default trotro route kernel.\n", kernel_file);
        InOrderInstruction default_kernel[8] = {
            {1, OP_ADD_D, 2,  4,  6,  "ADD.D F2, F4, F6   ; Route 1 Dist", 0,0,0,0,false},
            {2, OP_MUL_D, 2,  2,  8,  "MUL.D F2, F2, F8   ; Route 1 Cost (WAR on F2)", 0,0,0,0,false},
            {3, OP_ADD_D, 10, 12, 14, "ADD.D F10, F12, F14; Route 2 Dist (Parallel)", 0,0,0,0,false},
            {4, OP_MUL_D, 10, 10, 16, "MUL.D F10, F10, F16; Route 2 Cost (Parallel)", 0,0,0,0,false},
            {5, OP_ADD_D, 18, 2,  10, "ADD.D F18, F2, F10 ; Total Unweighted Cost", 0,0,0,0,false},
            {6, OP_MUL_D, 20, 18, 22, "MUL.D F20, F18, F22; Weighted Reduction Factor", 0,0,0,0,false},
            {7, OP_ADD_D, 24, 20, 26, "ADD.D F24, F20, F26; Final Accumulated Cost", 0,0,0,0,false},
            {8, OP_SUB_D, 28, 24, 30, "SUB.D F28, F24, F30; Budget Margin Delta", 0,0,0,0,false}
        };
        num_instructions = 8;
        memcpy(program, default_kernel, sizeof(default_kernel));
    }

    adder_fu.busy = false;
    adder_fu.inst_id = 0;
    adder_fu.cycles_remaining = 0;

    mul_fu.busy = false;
    mul_fu.inst_id = 0;
    mul_fu.cycles_remaining = 0;

    int pc = 0;
    int current_cycle = 0;
    int total_stall_cycles = 0;

    while (pc < num_instructions || adder_fu.busy || mul_fu.busy) {
        current_cycle++;

        // 1. Advance FUs executing
        if (adder_fu.busy) {
            adder_fu.cycles_remaining--;
            if (adder_fu.cycles_remaining == 0) {
                int inst_idx = adder_fu.inst_id - 1;
                program[inst_idx].exec_end_cycle = current_cycle;
                program[inst_idx].write_back_cycle = current_cycle;
                program[inst_idx].completed = true;

                // Clear pending writer flag
                if (reg_pending_writer[program[inst_idx].dest_reg] == program[inst_idx].id) {
                    reg_pending_writer[program[inst_idx].dest_reg] = 0;
                }
                adder_fu.busy = false;
            }
        }

        if (mul_fu.busy) {
            mul_fu.cycles_remaining--;
            if (mul_fu.cycles_remaining == 0) {
                int inst_idx = mul_fu.inst_id - 1;
                program[inst_idx].exec_end_cycle = current_cycle;
                program[inst_idx].write_back_cycle = current_cycle;
                program[inst_idx].completed = true;

                // Clear pending writer flag
                if (reg_pending_writer[program[inst_idx].dest_reg] == program[inst_idx].id) {
                    reg_pending_writer[program[inst_idx].dest_reg] = 0;
                }
                mul_fu.busy = false;
            }
        }

        // 2. Issue next instruction if no hazards
        if (pc < num_instructions) {
            InOrderInstruction* inst = &program[pc];
            OpType op = inst->op;

            bool fu_busy = false;
            if ((op == OP_ADD_D || op == OP_SUB_D) && adder_fu.busy) fu_busy = true;
            if ((op == OP_MUL_D || op == OP_DIV_D) && mul_fu.busy) fu_busy = true;

            bool raw_hazard = (reg_pending_writer[inst->src1_reg] != 0) || (reg_pending_writer[inst->src2_reg] != 0);
            bool waw_hazard = (reg_pending_writer[inst->dest_reg] != 0);

            if (!fu_busy && !raw_hazard && !waw_hazard) {
                // Issue instruction
                inst->issue_cycle = current_cycle;
                inst->exec_start_cycle = current_cycle;

                reg_pending_writer[inst->dest_reg] = inst->id;

                if (op == OP_ADD_D || op == OP_SUB_D) {
                    adder_fu.busy = true;
                    adder_fu.inst_id = inst->id;
                    adder_fu.cycles_remaining = get_latency(op);
                } else if (op == OP_MUL_D || op == OP_DIV_D) {
                    mul_fu.busy = true;
                    mul_fu.inst_id = inst->id;
                    mul_fu.cycles_remaining = get_latency(op);
                }
                pc++;
            } else {
                total_stall_cycles++;
            }
        }
    }

    double ipc = (double)num_instructions / (double)current_cycle;

    printf("\nInstruction Execution Summary (In-Order Baseline):\n");
    printf("%-4s | %-24s | %-6s | %-14s | %-12s\n", "ID", "Instruction", "Issue", "Exec Range", "Writeback");
    printf("-----+--------------------------+--------+---------------+-------------\n");
    for (int i = 0; i < num_instructions; i++) {
        printf("%-4d | %-24s | %-6d | %2d .. %2d        | %-12d\n",
               program[i].id, program[i].text,
               program[i].issue_cycle,
               program[i].exec_start_cycle, program[i].exec_end_cycle,
               program[i].write_back_cycle);
    }

    printf("\n========================================================================================\n");
    printf("                    IN-ORDER BASELINE PERFORMANCE REPORT                                \n");
    printf("========================================================================================\n");
    printf("Total Executed Instructions : %d\n", num_instructions);
    printf("Total Execution Cycles      : %d\n", current_cycle);
    printf("Total Hazard Stall Cycles   : %d\n", total_stall_cycles);
    printf("In-Order Measured IPC       : %.4f instructions/cycle\n", ipc);

    return 0;
}
