/**
 * @file tomasulo_sim.h
 * @brief Header for the Week 2 Tomasulo Simulator Engine.
 * 
 * Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design
 * Project 5: Tomasulo on the Trotro Network
 */

#ifndef TOMASULO_SIM_H
#define TOMASULO_SIM_H

#include "reservation_station.h"
#include "register_status_table.h"
#include "cdb.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NUM_ADD_RS 3
#define NUM_MUL_RS 3

#define LATENCY_ADD 2
#define LATENCY_SUB 2
#define LATENCY_MUL 6
#define LATENCY_DIV 10

/**
 * @brief Program instruction structure with cycle-accurate timing metadata.
 */
typedef struct {
    int id;                     /**< Dynamic Instruction ID */
    OpType op;                  /**< Operation type */
    int dest_reg;               /**< Destination architectural register index (0..31) */
    int src1_reg;               /**< Source 1 architectural register index (0..31) */
    int src2_reg;               /**< Source 2 architectural register index (0..31) */
    char text[64];              /**< Assembly textual representation */
    int issue_cycle;            /**< Cycle when instruction was issued */
    int exec_start_cycle;       /**< Cycle when execution started in FU */
    int exec_end_cycle;         /**< Cycle when FU execution finished */
    int write_cdb_cycle;        /**< Cycle when result was broadcast on CDB */
    bool completed;             /**< Completion flag */
} Instruction;

typedef struct {
    bool occupied;
    Tag tag;
    double result;
    int inst_id;
} CDBBufferEntry;

/**
 * @brief Simulator state encapsulate.
 */
typedef struct {
    RegisterStatusTable rst;                    /**< Register file and status table (Qi) */
    ReservationStation add_rs[NUM_ADD_RS];      /**< Adder reservation stations (ADD1..ADD3) */
    ReservationStation mul_rs[NUM_MUL_RS];      /**< Multiplier reservation stations (MUL1..MUL3) */
    CommonDataBus cdb;                          /**< Common Data Bus state */
    CDBBufferEntry waiting_cdb_buffer;          /**< Explicit buffer holding result of losing FU in CDB arbitration */
    
    Instruction* program;                       /**< Instruction stream */
    int num_instructions;                       /**< Total instructions */
    int pc;                                     /**< Program counter (next instruction to issue) */
    int current_cycle;                          /**< Current simulation cycle */
    int structural_stalls;                      /**< Count of structural hazard stall cycles */
    bool disable_latency_invariant_check;       /**< Testing override flag for unit tests */
} TomasuloSim;

/* Simulator API */
void tomasulo_init(TomasuloSim* sim, Instruction* insts, int count);
int  tomasulo_get_latency(OpType op);
ReservationStation* tomasulo_find_free_rs(TomasuloSim* sim, OpType op);

/* Three Core Pipeline Phases */
void tomasulo_step_write_result(TomasuloSim* sim);
void tomasulo_step_execute(TomasuloSim* sim);
bool tomasulo_step_issue(TomasuloSim* sim);

/* Cycle Step & Run */
void tomasulo_step_cycle(TomasuloSim* sim);
bool tomasulo_is_complete(const TomasuloSim* sim);
void tomasulo_print_state(const TomasuloSim* sim);
void tomasulo_export_traces(const TomasuloSim* sim, const char* rs_csv_path, const char* cdb_log_path);
double tomasulo_get_ipc(const TomasuloSim* sim);

#ifdef __cplusplus
}
#endif

#endif /* TOMASULO_SIM_H */
