# Project 5 Responsibility Assignment Matrix (RACI Matrix)

**Course:** CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems and Design  
**Project:** Project 5: Tomasulo on the Trotro Network  
**Repository:** [`Tomasulo_Project`](https://github.com/DNAccept/Tomasulo_Project.git)

---

## 1. Project Roles & Feature Branch Mapping

| Role Abbreviation | Full Role Title | Assigned Git Branch | Primary Scope & Responsibilities |
|:---:|:---|:---|:---|
| **PM** | Project Manager & Architecture Lead | `integration` | Project coordination, architecture design, CDB policy, integration merges, schedule adherence, defense oversight. |
| **CPP** | C/C++ Implementation & Performance Lead | `cpp-lead` | Cycle-accurate Tomasulo simulator engine, hardware structs (RS, Qi table, CDB), in-order baseline, performance optimization. |
| **PY/MAT** | Python/MATLAB Experimentation & Data Analysis Lead | `python-matlab-lead` | Route-optimisation kernel generation, analytical IPC model, benchmark automation script, CSV data processing, figure plotting. |
| **DOCS** | Testing, Validation, Documentation & Reproducibility Lead | `test-docs-lead` | Unit test harnesses, hand-trace validation, IEEE technical report, defense presentation deck, AI-use declaration, reproducibility audits. |

---

## 2. RACI Definitions

- **R — Responsible:** The role that performs the work to create the deliverable.
- **A — Accountable:** The sole role with final approval and ownership for the deliverable (*exactly one Accountable role per task*).
- **C — Consulted:** Roles providing input, specs, code, or reviews required to complete the task.
- **I — Informed:** Roles kept updated on progress and outcomes.

---

## 3. RACI Matrix across Weeks 1–4 Deliverables

| Deliverable ID | Week | Project 5 Schedule Deliverable | PM | CPP | PY/MAT | DOCS | Accountable Lead |
|:---:|:---:|:---|:---:|:---:|:---:|:---:|:---|
| **W1-1** | Week 1 | Repository Structure, Git Branching & Workflow Setup | **A** | C | C | R | PM & Architecture Lead |
| **W1-2** | Week 1 | Reference Simulator (`demo_tomasulo.c`) Trace & Hand Trace Verification | **A** | R | I | R | PM & Architecture Lead |
| **W1-3** | Week 1 | Hardware Data Structure Specifications (`RS`, `Qi Table`, `CDB` headers) | **A** | R | C | C | PM & Architecture Lead |
| **W1-4** | Week 1 | CDB Arbitration Policy & Simultaneous Collision Test (`test_cdb_simultaneous.c`) | **A** | R | I | R | PM & Architecture Lead |
| **W1-5** | Week 1 | Tomasulo (1967) Paper Review Deck & Project Proposal (`project_proposal.md`) | C | I | C | **A** | Testing & Docs Lead |
| **W2-1** | Week 2 | Full Cycle-Accurate Tomasulo Simulator Engine (`tomasulo_sim.c`/`.h`) | C | **A** | I | C | C/C++ Performance Lead |
| **W2-2** | Week 2 | WAR & WAW Hazard Elimination via Tag Renaming & CDB Forwarding | C | **A** | I | C | C/C++ Performance Lead |
| **W2-3** | Week 2 | Starter Code Scaffold & Interactive TODOs (`starter_tomasulo.c`) | I | **A** | I | C | C/C++ Performance Lead |
| **W2-4** | Week 2 | Automated Unit Test Harness (`test_war_waw.c`) & Hazard Assertions | I | C | I | **A** | Testing & Docs Lead |
| **W2-5** | Week 2 | Week 2 Milestone Report & Execution Trace Evidence (`WEEK2_REPORT.md`) | C | C | I | **A** | Testing & Docs Lead |
| **W3-1** | Week 3 | Trotro Route-Cost Optimization Kernel Generator (`gen_kernel.py`) | C | C | **A** | I | Python/MATLAB Lead |
| **W3-2** | Week 3 | In-Order Baseline Execution Engine (`inorder_baseline.c`) | I | **A** | C | I | C/C++ Performance Lead |
| **W3-3** | Week 3 | Analytical IPC-Sensitivity Model (`ipc_sensitivity_model.m`) | C | C | **A** | I | Python/MATLAB Lead |
| **W3-4** | Week 3 | Parametric Benchmark Sweeps & Data Processing (`analyze_results.py`, `results/raw/`) | C | C | **A** | C | Python/MATLAB Lead |
| **W3-5** | Week 3 | Publication-Ready Figures & Visualization Artifacts (`results/figures/`) | C | I | **A** | C | Python/MATLAB Lead |
| **W4-1** | Week 4 | Innovation Challenge Extension (Speculation Stub / Multi-CDB Arbiter) | **A** | R | R | C | PM & Architecture Lead |
| **W4-2** | Week 4 | IEEE-Style Final Technical Report (`report/`) | C | C | C | **A** | Testing & Docs Lead |
| **W4-3** | Week 4 | Final Defence Presentation Deck & Paper Review (`presentation/`) | **A** | C | C | R | PM & Architecture Lead |
| **W4-4** | Week 4 | Reproducibility Package Audit & Git Branch Release Merge (`integration` -> `main`) | **A** | C | C | R | PM & Architecture Lead |
| **W4-5** | Week 4 | Final AI-Use Declaration & Compliance Audit (`ai_use_declaration/`) | C | I | I | **A** | Testing & Docs Lead |

---

## 4. Responsibility Summary by Role

- **PM & Architecture Lead (`integration`):**
  - **Accountable for 8 key deliverables:** W1-1, W1-2, W1-3, W1-4, W4-1, W4-3, W4-4.
  - Controls overall system timing, CDB arbitration policy, integration merges, innovation challenge scope, and final defense presentation.
- **C/C++ Implementation & Performance Lead (`cpp-lead`):**
  - **Accountable for 4 core execution deliverables:** W2-1, W2-2, W2-3, W3-2.
  - Controls the cycle-accurate C simulator engine, hardware structure methods, hazard elimination, and in-order baseline comparison.
- **Python/MATLAB Experimentation & Data Analysis Lead (`python-matlab-lead`):**
  - **Accountable for 4 experimental & modeling deliverables:** W3-1, W3-3, W3-4, W3-5.
  - Controls kernel generation, analytical IPC modeling, data extraction pipeline, and performance plots.
- **Testing, Validation, Documentation & Reproducibility Lead (`test-docs-lead`):**
  - **Accountable for 4 validation & report deliverables:** W1-5, W2-4, W2-5, W4-2, W4-5.
  - Controls test suites, hand-trace verification, milestone & final IEEE reports, AI declaration logs, and end-to-end reproducibility.
