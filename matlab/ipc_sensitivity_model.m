function results = ipc_sensitivity_model(rs_counts, cdb_widths, ilp_ratio, avg_latency)
% IPC_SENSITIVITY_MODEL  Analytical IPC-vs-RS-count and IPC-vs-CDB-width model.
%
% Course: CPEN 315 / CPEN 733 -- Advanced Computer Architecture Systems and Design
% Project 5: Tomasulo on the Trotro Network
% Owner: Python/MATLAB Data & Analysis Lead
%
% WHAT THIS IS FOR
%   Project brief, Experimental Design (Sec. L), requires: "IPC vs.
%   reservation-station count (MATLAB analytical model validated against
%   measured data)." This function produces that analytical curve, plus
%   the equivalent IPC-vs-CDB-width curve. In Week 3, overlay your
%   measured simulator points on top of these analytical curves in the
%   same figure (see plot_measured_overlay() below) -- the brief requires
%   the two to be shown together, not the analytical model alone.
%
% MODEL (documented so it can be defended live, per Sec. E instructions)
%   Two structural bottlenecks cap achievable IPC independently of each
%   other; we take the tighter (minimum) of the two, then apply the
%   kernel's ILP ceiling on top:
%
%   1. Reservation-station bound: with r reservation stations available
%      for a functional-unit type and average operation latency L, at
%      most r operations of that type can be in flight at once, so the
%      max sustainable issue rate for that type is r / L per cycle. We
%      saturate this toward 1.0 IPC as r grows (diminishing returns once
%      r exceeds the kernel's actual available parallelism):
%         IPC_rs(r) = ilp_ratio_ceiling * (1 - exp(-r / L))
%
%   2. CDB-width bound: with w broadcasts/cycle, the write-back stage can
%      retire at most w instructions/cycle, so:
%         IPC_cdb(w) = min(w, ilp_ratio_ceiling_instructions_per_cycle)
%
%   ilp_ratio (0-1, from datasets/team_kernel_meta.json, produced by
%   gen_tomasulo_kernel.py) scales the achievable ceiling: a kernel that
%   is only 60% parallel instructions cannot sustain arbitrarily high IPC
%   no matter how much hardware you throw at it.
%
%   THIS IS A STARTING MODEL, NOT A FINAL ONE. Week 3 TODO: once you have
%   measured IPC from the real simulator, compare against these curves;
%   if the fit is poor, revisit the exponential-saturation assumption in
%   IPC_rs and be ready to justify (or replace) it at the defence, per
%   the rubric's "IPC analysis" criterion (justify the model's fit to
%   measured data).
%
% INPUTS
%   rs_counts   vector of reservation-station counts to evaluate, e.g. 1:6
%   cdb_widths  vector of CDB widths to evaluate, e.g. 1:3
%   ilp_ratio   scalar in (0,1], from team_kernel_meta.json "ilp_ratio"
%   avg_latency scalar, average functional-unit latency in cycles
%               (e.g. weighted average of ADD_D/MUL_D latencies from
%               configs/fu_latencies.json for your kernel's instruction mix)
%
% OUTPUT
%   results  struct with fields:
%     .rs_counts, .ipc_vs_rs   -- for the RS-count sensitivity plot
%     .cdb_widths, .ipc_vs_cdb -- for the CDB-width sensitivity plot
%
% EXAMPLE
%   results = ipc_sensitivity_model(1:6, 1:3, 0.6667, 4.0);
%   plot(results.rs_counts, results.ipc_vs_rs, '-o');
%
% See run_ipc_sensitivity_demo.m in this folder for a runnable example
% that also saves the two required figures to results/figures/.

    if nargin < 4
        error('ipc_sensitivity_model:missingArgs', ...
            'Usage: ipc_sensitivity_model(rs_counts, cdb_widths, ilp_ratio, avg_latency)');
    end
    if ilp_ratio <= 0 || ilp_ratio > 1
        error('ipc_sensitivity_model:badRatio', 'ilp_ratio must be in (0, 1].');
    end

    % --- IPC vs. reservation-station count ---------------------------------
    % Ceiling IPC this kernel can ever reach, given its ILP ratio.
    ilp_ceiling = ilp_ratio / 1.0;  % instructions/cycle ceiling, kernel-limited
    ipc_vs_rs = ilp_ceiling * (1 - exp(-rs_counts ./ avg_latency));

    % --- IPC vs. CDB width ---------------------------------------------------
    ipc_vs_cdb = min(cdb_widths, ilp_ceiling);

    results.rs_counts  = rs_counts;
    results.ipc_vs_rs  = ipc_vs_rs;
    results.cdb_widths = cdb_widths;
    results.ipc_vs_cdb = ipc_vs_cdb;
    results.ilp_ratio  = ilp_ratio;
    results.avg_latency = avg_latency;
end
