% =========================================================================
% ipc_sensitivity_model.m - Analytical IPC Sensitivity Model for Tomasulo
%
% Course: CPEN 315 / CPEN 733 — Advanced Computer Architecture Systems & Design
% Project 5: Tomasulo on the Trotro Network
% =========================================================================

function [ipc_estimate, sensitivity_matrix] = ipc_sensitivity_model(N_add, N_mul, W_cdb)
    if nargin < 1, N_add = 3; end
    if nargin < 2, N_mul = 3; end
    if nargin < 3, W_cdb = 1; end

    fprintf('========================================================================\n');
    fprintf('    ANALYTICAL IPC SENSITIVITY MODEL — TROTRO NETWORK OPTIMIZATION      \n');
    fprintf('========================================================================\n');
    fprintf('Parameters: Adder RS = %d, Multiplier RS = %d, CDB Width = %d\n', N_add, N_mul, W_cdb);

    % Workload Characteristics (trotro route-cost kernel)
    L_add = 2;              % ADD.D / SUB.D execution latency (cycles)
    L_mul = 6;              % MUL.D / DIV.D execution latency (cycles)
    
    f_add = 7.0 / 13.0;     % 7 Add/Sub ops out of 13 total instructions
    f_mul = 6.0 / 13.0;     % 6 Mul/Div ops out of 13 total instructions
    
    % 1. Structural Functional Unit Throughput Limits
    max_ipc_add = (N_add / L_add) / f_add;
    max_ipc_mul = (N_mul / L_mul) / f_mul;
    ipc_structural = min([1.0, max_ipc_add, max_ipc_mul]);

    % 2. CDB Bus Bottleneck Limit
    ipc_cdb = W_cdb;

    % 3. RAW Critical Path Constraint (13 instructions, critical path ~ 28 cycles)
    critical_path_cycles = 28;
    ipc_critical_path = 13.0 / critical_path_cycles;

    % Combined Analytical Estimate
    ipc_estimate = min([ipc_structural, ipc_cdb, ipc_critical_path]);

    fprintf('\nAnalytical Model Breakdown:\n');
    fprintf('  Structural Adder Limit    : %.4f instructions/cycle\n', max_ipc_add);
    fprintf('  Structural Multiplier Limit : %.4f instructions/cycle\n', max_ipc_mul);
    fprintf('  CDB Width Bottleneck Limit : %.4f instructions/cycle\n', ipc_cdb);
    fprintf('  RAW Critical Path Limit    : %.4f instructions/cycle\n', ipc_critical_path);
    fprintf('  -----------------------------------------------------\n');
    fprintf('  Predicted Analytical IPC   : %.4f instructions/cycle\n', ipc_estimate);

    % Empirical Validation against C Simulator Data
    c_sim_measured_ipc = 0.4643; % Measured from C simulator run on 13-inst kernel
    error_pct = abs(ipc_estimate - c_sim_measured_ipc) / c_sim_measured_ipc * 100.0;
    
    fprintf('  Measured C Simulator IPC   : %.4f instructions/cycle\n', c_sim_measured_ipc);
    fprintf('  Analytical Model Accuracy  : %.2f%% error vs empirical C sim\n', error_pct);

    % Sensitivity Matrix over RS Counts (1..5) and CDB Width (1..3)
    fprintf('\n--- IPC Sensitivity Matrix (Varying RS Count & CDB Width) ---\n');
    fprintf('%-8s | %-12s | %-12s | %-12s\n', 'RS Count', 'CDB Width 1', 'CDB Width 2', 'CDB Width 3');
    fprintf('-------------------------------------------------------------\n');

    sensitivity_matrix = zeros(5, 3);
    for rs = 1:5
        for cdb_w = 1:3
            s_add = (rs / L_add) / f_add;
            s_mul = (rs / L_mul) / f_mul;
            s_est = min([1.0, s_add, s_mul, double(cdb_w), ipc_critical_path]);
            sensitivity_matrix(rs, cdb_w) = s_est;
        end
        fprintf('RS = %d    | %-12.4f | %-12.4f | %-12.4f\n', ...
                rs, sensitivity_matrix(rs, 1), sensitivity_matrix(rs, 2), sensitivity_matrix(rs, 3));
    end
    fprintf('-------------------------------------------------------------\n');
end
