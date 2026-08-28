% run_ipc_sensitivity_demo.m
%
% Course: CPEN 315 / CPEN 733 -- Advanced Computer Architecture Systems and Design
% Project 5: Tomasulo on the Trotro Network
% Owner: Python/MATLAB Data & Analysis Lead
%
% WHAT THIS DOES (Week 1)
%   Calls ipc_sensitivity_model.m with placeholder values so you can prove
%   the model + plotting pipeline runs end-to-end today, and saves the two
%   required figures into results/figures/:
%     - ipc_vs_rs_count_model.png
%     - ipc_vs_cdb_width_model.png
%
% WEEK 3 TODO
%   Replace the placeholder ilp_ratio/avg_latency below with the real
%   values from datasets/team_kernel_meta.json, and call
%   plot_measured_overlay() (bottom of this file) with your actual
%   measured (rs_count, ipc) and (cdb_width, ipc) points from
%   results/processed/ so the analytical curve and measured points appear
%   on the same figure, as required by Sec. L.
%
% Run from the repository root:
%   >> cd matlab
%   >> run_ipc_sensitivity_demo

% --- Week 1 placeholder values -------------------------------------------
% TODO (Week 3): read these from ../datasets/team_kernel_meta.json and
% ../configs/fu_latencies.json instead of hard-coding them here.
ilp_ratio_placeholder   = 0.6667;  % matches the demo kernel's ILP ratio
avg_latency_placeholder = 4.0;     % rough average of ADD_D=2, MUL_D=6

rs_counts  = 1:6;
cdb_widths = 1:3;

results = ipc_sensitivity_model(rs_counts, cdb_widths, ...
    ilp_ratio_placeholder, avg_latency_placeholder);

fprintf('IPC vs RS count (analytical, placeholder ILP ratio):\n');
disp([results.rs_counts; results.ipc_vs_rs]');

fprintf('IPC vs CDB width (analytical, placeholder ILP ratio):\n');
disp([results.cdb_widths; results.ipc_vs_cdb]');

% --- Ensure output folder exists ------------------------------------------
fig_dir = fullfile('..', 'results', 'figures');
if ~exist(fig_dir, 'dir')
    mkdir(fig_dir);
end

% --- Figure 1: IPC vs. reservation-station count --------------------------
fig1 = figure('Visible', 'off');
plot(results.rs_counts, results.ipc_vs_rs, '-o', 'LineWidth', 1.5);
xlabel('Reservation stations per functional-unit type');
ylabel('IPC (analytical model)');
title('IPC Sensitivity to Reservation-Station Count');
grid on;
saveas(fig1, fullfile(fig_dir, 'ipc_vs_rs_count_model.png'));
close(fig1);

% --- Figure 2: IPC vs. CDB width -------------------------------------------
fig2 = figure('Visible', 'off');
plot(results.cdb_widths, results.ipc_vs_cdb, '-s', 'LineWidth', 1.5);
xlabel('CDB width (broadcasts/cycle)');
ylabel('IPC (analytical model)');
title('IPC Sensitivity to CDB Width');
grid on;
saveas(fig2, fullfile(fig_dir, 'ipc_vs_cdb_width_model.png'));
close(fig2);

fprintf('Saved %s\n', fullfile(fig_dir, 'ipc_vs_rs_count_model.png'));
fprintf('Saved %s\n', fullfile(fig_dir, 'ipc_vs_cdb_width_model.png'));

% ---------------------------------------------------------------------------
function plot_measured_overlay(model_x, model_y, measured_x, measured_y, ...
                                x_label, out_path)
% PLOT_MEASURED_OVERLAY  Week 3 helper: overlay measured simulator points
% on the analytical curve in one figure, as required by Sec. L.
%
%   plot_measured_overlay(results.rs_counts, results.ipc_vs_rs, ...
%       measured_rs_counts, measured_ipc, ...
%       'Reservation stations per functional-unit type', ...
%       fullfile('..','results','figures','ipc_vs_rs_count_validated.png'));
    fig = figure('Visible', 'off');
    plot(model_x, model_y, '-', 'LineWidth', 1.5, 'DisplayName', 'Analytical model');
    hold on;
    plot(measured_x, measured_y, 'o', 'MarkerSize', 8, 'DisplayName', 'Measured (simulator)');
    hold off;
    xlabel(x_label);
    ylabel('IPC');
    legend('Location', 'best');
    grid on;
    saveas(fig, out_path);
    close(fig);
end
