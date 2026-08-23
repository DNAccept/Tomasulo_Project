/**
 * @file starter_tomasulo.c
 * @brief Starter template for Tomasulo's Algorithm Simulator.
 * 
 * Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
 * Project 5: Tomasulo on the Trotro Network
 * 
 * Instructions:
 * Replace the TODO sections in issue(), execute(), and write_result()
 * to build your cycle-accurate simulator.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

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

typedef enum {
    TAG_NONE = 0,
    TAG_ADD1,
    TAG_ADD2,
    TAG_ADD3,
    TAG_MUL1,
    TAG_MUL2,
    TAG_MUL3
} Tag;

typedef struct {
    int id;
    OpType op;
    int dest_reg;
    int src1_reg;
    int src2_reg;
    char text[48];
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
    int inst_id;
    int remaining_cycles;
    bool executing;
} ReservationStation;

typedef struct {
    Tag qi; /* TAG_NONE if valid in register file */
} RegisterStatus;

typedef struct {
    bool valid;
    Tag tag;
    double value;
    int inst_id;
} CommonDataBus;

/* Simulator State */
static double reg_file[NUM_REGS];
static RegisterStatus reg_status[NUM_REGS];
static ReservationStation add_rs[NUM_ADD_RS];
static ReservationStation mul_rs[NUM_MUL_RS];
static CommonDataBus cdb;

static Instruction* program = NULL;
static int num_instructions = 0;
static int pc = 0;
static int current_cycle = 0;

const char* op_str(OpType op) {
    switch (op) {
        case OP_ADD_D: return "ADD.D";
        case OP_SUB_D: return "SUB.D";
        case OP_MUL_D: return "MUL.D";
        case OP_DIV_D: return "DIV.D";
        default:       return "NONE ";
    }
}

const char* tag_str(Tag tag) {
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

int get_latency(OpType op) {
    switch (op) {
        case OP_ADD_D: return LATENCY_ADD;
        case OP_SUB_D: return LATENCY_SUB;
        case OP_MUL_D: return LATENCY_MUL;
        case OP_DIV_D: return LATENCY_DIV;
        default:       return 1;
    }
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

/**
 * @brief Phase 1: Write Result & Common Data Bus (CDB) Broadcast
 * 
 * TODO:
 * 1. Find reservation stations with execution complete (remaining_cycles == 0).
 * 2. If multiple stations complete, arbitrate for the single CDB.
 * 3. Broadcast (tag, value) on the CDB.
 * 4. Snooping:
 *    - Update waiting reservation stations (Qj/Qk matches broadcast tag).
 *    - Update register file if RegisterStatus[dest].qi == broadcast tag.
 * 5. Free the broadcasting reservation station.
 */
void step_write_result() {
    cdb.valid = false;
    /* TODO: Student Implementation */
}

/**
 * @brief Phase 2: Execute Functional Units
 * 
 * TODO:
 * 1. For each busy reservation station, check if operands are ready (Qj == TAG_NONE && Qk == TAG_NONE).
 * 2. Transition station to executing and decrement remaining_cycles.
 * 3. When remaining_cycles hits 0, mark execution as complete.
 */
void step_execute() {
    /* TODO: Student Implementation */
}

/**
 * @brief Phase 3: Issue Instruction
 * 
 * TODO:
 * 1. Check if PC has instructions remaining.
 * 2. Find a free reservation station matching the instruction's operation.
 * 3. Read source operands from register file or status table:
 *    - If reg_status[src].qi == TAG_NONE -> copy Vj/Vk from reg_file.
 *    - Else -> set Qj/Qk to reg_status[src].qi.
 * 4. Tag destination register: reg_status[dest].qi = rs->tag.
 * 5. Advance PC and record issue cycle.
 */
void step_issue() {
    /* TODO: Student Implementation */
}

void init_simulator(Instruction* insts, int count) {
    program = insts;
    num_instructions = count;
    pc = 0;
    current_cycle = 0;

    for (int i = 0; i < NUM_REGS; i++) {
        reg_file[i] = 0.0;
        reg_status[i].qi = TAG_NONE;
    }

    for (int i = 0; i < NUM_ADD_RS; i++) {
        add_rs[i].tag = TAG_ADD1 + i;
        add_rs[i].busy = false;
        add_rs[i].op = OP_NONE;
        add_rs[i].qj = TAG_NONE;
        add_rs[i].qk = TAG_NONE;
        add_rs[i].vj = 0.0;
        add_rs[i].vk = 0.0;
        add_rs[i].remaining_cycles = 0;
        add_rs[i].executing = false;
        add_rs[i].inst_id = 0;
    }

    for (int i = 0; i < NUM_MUL_RS; i++) {
        mul_rs[i].tag = TAG_MUL1 + i;
        mul_rs[i].busy = false;
        mul_rs[i].op = OP_NONE;
        mul_rs[i].qj = TAG_NONE;
        mul_rs[i].qk = TAG_NONE;
        mul_rs[i].vj = 0.0;
        mul_rs[i].vk = 0.0;
        mul_rs[i].remaining_cycles = 0;
        mul_rs[i].executing = false;
        mul_rs[i].inst_id = 0;
    }

    cdb.valid = false;
}

int main() {
    printf("Tomasulo Algorithm Starter Code (Scaffold with TODOs)\n");
    return 0;
}
