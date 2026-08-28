clear; clc; close all;

% ---------------------------------------------------------------------
% 1. Load team-specific parameters from configs/ (Week 2 task)
% ---------------------------------------------------------------------
% Rule (configs/README.md): never hard-code seeds, RS counts, or
% latencies -- always read them from configs/ so a reviewer can swap in
% an unseen configuration and rerun.

repo_root = fileparts(pwd);           % assumes this script is run from matlab/
fu_lat_path   = fullfile(repo_root, 'configs', 'fu_latencies.json');
rs_count_path = fullfile(repo_root, 'configs', 'rs_counts.json');

if exist(fu_lat_path, 'file') && exist(rs_count_path, 'file')
    fu = jsondecode(fileread(fu_lat_path));
    rs = jsondecode(fileread(rs_count_path));
    L_add = fu.ADD_D_latency_cycles;
    L_mul = fu.MUL_D_latency_cycles;
    N_add_baseline = numel(rs.adder_tags);
    N_mul_baseline = numel(rs.multiplier_tags);
    fprintf('Loaded configs: ADD latency=%d, MUL latency=%d, N_ADD=%d, N_MUL=%d\n', ...
        L_add, L_mul, N_add_baseline, N_mul_baseline);
else
    % Fallback defaults (H&P illustrative figures) so the script still
    % runs stand-alone in Week 1 before configs/ is finalised.
    warning('configs/ not found relative to pwd -- using H&P baseline defaults.');
    L_add = 2;
    L_mul = 6;
    N_add_baseline = 3;
    N_mul_baseline = 3;
end

% Parallel-section ILP ratio: read from the generated kernel if present,
% else fall back to a placeholder so the sweep still runs in Week 1.
kernel_glob = dir(fullfile(repo_root, 'datasets', 'kernel_seed_*.json'));
if ~isempty(kernel_glob)
    kernel = jsondecode(fileread(fullfile(kernel_glob(1).folder, kernel_glob(1).name)));
    ilp_ratio = kernel.ilp_stats.parallel_ilp_ratio;
    fprintf('Loaded kernel %s: parallel ILP ratio = %.4f\n', kernel_glob(1).name, ilp_ratio);
else
    warning('No datasets/kernel_seed_*.json found yet -- using placeholder ILP ratio 0.6.');
    ilp_ratio = 0.6;
end

cdb_width_baseline = 1;   % Project 5 §C: "1 broadcast/cycle assumed as baseline"

% ---------------------------------------------------------------------
% 2. Analytical IPC model
% ---------------------------------------------------------------------
% Reasoning (documented here for the report / defence -- Python/MATLAB
% Lead "must justify the model's fit to measured data"):
%
%   Parallel-section rate (Little's Law): a functional-unit class with
%   N reservation stations and per-op latency L can sustain at most
%   N/L completions per cycle before the stations themselves become the
%   bottleneck (structural hazard, Project 5 §G). Summed across the
%   adder and multiplier classes, and capped by both the single-issue
%   front end (1 instr/cycle) and the CDB's broadcast width:
%
%       parallel_ipc = min(N_add/L_add + N_mul/L_mul, cdb_width, 1)
%
%   Sequential-section rate: each instruction in the reduction chain is
%   a true RAW dependency on the previous one, so it cannot start
%   executing until the prior result has been produced AND broadcast.
%   Approximate per-instruction latency = L_add + 1 (one cycle for the
%   CDB broadcast/capture), giving:
%
%       sequential_ipc = 1 / (L_add + 1)
%
%   Combined IPC: total_instructions / total_cycles is a RATE, so the
%   two phases combine as a *weighted harmonic mean* (weighted by the
%   fraction of instructions in each phase), not a simple average:
%
%       ipc = 1 / ( ilp_ratio/parallel_ipc + (1-ilp_ratio)/sequential_ipc )
%
function ipc = tomasulo_ipc_model(N_add, N_mul, cdb_width, L_add, L_mul, ilp_ratio)
    parallel_ipc   = min([N_add / L_add + N_mul / L_mul, cdb_width, 1]);
    sequential_ipc = 1 / (L_add + 1);
    ipc = 1 / (ilp_ratio / parallel_ipc + (1 - ilp_ratio) / sequential_ipc);
end

% ---------------------------------------------------------------------
% 3. Sweep 1: IPC vs. reservation-station count (§L required plot)
% ---------------------------------------------------------------------
rs_counts = 1:8;
ipc_vs_rs = zeros(size(rs_counts));
for i = 1:numel(rs_counts)
    n = rs_counts(i);
    ipc_vs_rs(i) = tomasulo_ipc_model(n, n, cdb_width_baseline, L_add, L_mul, ilp_ratio);
end

figure('Name', 'IPC vs Reservation-Station Count');
plot(rs_counts, ipc_vs_rs, '-o', 'LineWidth', 1.8, 'MarkerFaceColor', 'b');
hold on;
yline(1.0, '--k', 'Issue-width limit (1 instr/cycle)');
xlabel('Reservation stations per functional-unit type (N_{ADD} = N_{MUL} = N)');
ylabel('IPC (instructions/cycle)');
title(sprintf('Analytical IPC vs. RS Count (ILP ratio = %.2f, CDB width = %d)', ...
    ilp_ratio, cdb_width_baseline));
grid on;

% --- Overlay measured data once available (Week 3/4) -----------------
measured = load_measured_points(repo_root);
if ~isempty(measured)
    scatter(measured.rs_count, measured.ipc, 60, 'r', 'filled', ...
        'DisplayName', 'Measured (simulator)');
    legend('Analytical model', 'Issue-width limit', 'Measured (simulator)', ...
        'Location', 'southeast');
else
    legend('Analytical model', 'Issue-width limit', 'Location', 'southeast');
    text(rs_counts(end)*0.55, ipc_vs_rs(1)*0.3, ...
        {'No measured data yet.', 'Run analyze\_tomasulo\_trace.py at several', ...
         'RS counts once the simulator exists (Week 3), then', ...
         're-run this script to overlay measured points here.'}, ...
        'FontSize', 8, 'Color', [0.4 0.4 0.4]);
end
saveas(gcf, fullfile(repo_root, 'results', 'figures', 'ipc_vs_rs_count.png'));

% ---------------------------------------------------------------------
% 4. Sweep 2: IPC vs. CDB width (Level-3 "second CDB" extension, §I)
% ---------------------------------------------------------------------
cdb_widths = 1:3;
ipc_vs_cdb = zeros(size(cdb_widths));
for i = 1:numel(cdb_widths)
    ipc_vs_cdb(i) = tomasulo_ipc_model(N_add_baseline, N_mul_baseline, ...
        cdb_widths(i), L_add, L_mul, ilp_ratio);
end

figure('Name', 'IPC vs CDB Width');
bar(cdb_widths, ipc_vs_cdb, 0.5, 'FaceColor', [0.2 0.4 0.7]);
xlabel('CDB width (broadcasts/cycle)');
ylabel('IPC (instructions/cycle)');
title(sprintf('Analytical IPC vs. CDB Width (N_{ADD}=%d, N_{MUL}=%d, ILP ratio=%.2f)', ...
    N_add_baseline, N_mul_baseline, ilp_ratio));
grid on;
saveas(gcf, fullfile(repo_root, 'results', 'figures', 'ipc_vs_cdb_width.png'));

fprintf('\nSweep complete.\n');
fprintf('IPC vs RS count : '); disp(ipc_vs_rs);
fprintf('IPC vs CDB width: '); disp(ipc_vs_cdb);

% ---------------------------------------------------------------------
% Helper: load measured (rs_count, ipc) points once the team has run
% analyze_tomasulo_trace.py at multiple reservation-station counts.
% Expected convention: results/processed/ipc_summary_rsN.json for each
% N tested, each containing metrics.ipc (written by
% analyze_tomasulo_trace.py). Returns [] if none are found yet.
% ---------------------------------------------------------------------
function measured = load_measured_points(repo_root)
    measured = [];
    pattern = fullfile(repo_root, 'results', 'processed', 'ipc_summary_rs*.json');
    files = dir(pattern);
    if isempty(files)
        return;
    end
    rs_counts = [];
    ipcs = [];
    for i = 1:numel(files)
        tok = regexp(files(i).name, 'ipc_summary_rs(\d+)\.json', 'tokens');
        if isempty(tok)
            continue;
        end
        n = str2double(tok{1}{1});
        data = jsondecode(fileread(fullfile(files(i).folder, files(i).name)));
        rs_counts(end+1) = n; %#ok<AGROW>
        ipcs(end+1) = data.metrics.ipc; %#ok<AGROW>
    end
    if ~isempty(rs_counts)
        [rs_counts, order] = sort(rs_counts);
        ipcs = ipcs(order);
        measured.rs_count = rs_counts;
        measured.ipc = ipcs;
    end
end
