# Verify theoretical ceiling and ceiling percentages for Seed-42 kernel

n_total = 11
n_parallel = 8
n_sequential = 3

ilp_ratio = n_parallel / n_total  # 8/11
seq_ratio = n_sequential / n_total # 3/11

L_add = 2
L_mul = 6

parallel_ipc = 1.0 # capped by single-issue front end
sequential_ipc = 1.0 / (L_add + 1) # 1/3

denom = (ilp_ratio / parallel_ipc) + (seq_ratio / sequential_ipc)
ipc_ceiling = 1.0 / denom

exact_ceiling_frac = 11.0 / 17.0

measured_cycles_1cdb = 23
measured_ipc_1cdb = 11.0 / 23.0

pct_1cdb = (measured_ipc_1cdb / ipc_ceiling) * 100.0
exact_pct_1cdb = (17.0 / 23.0) * 100.0

measured_cycles_2cdb = 23
measured_ipc_2cdb = 11.0 / 23.0

pct_2cdb = (measured_ipc_2cdb / ipc_ceiling) * 100.0

print(f"ILP Ratio               : {ilp_ratio:.6f} (8/11)")
print(f"Parallel IPC Capacity   : {parallel_ipc:.4f}")
print(f"Sequential IPC Capacity : {sequential_ipc:.6f} (1/3)")
print(f"Theoretical IPC Ceiling : {ipc_ceiling:.6f} (11/17 = {exact_ceiling_frac:.6f})")
print(f"Measured 1-CDB IPC      : {measured_ipc_1cdb:.6f} (11/23)")
print(f"1-CDB Ceiling Achieved  : {pct_1cdb:.2f}% (17/23 = {exact_pct_1cdb:.2f}%)")
print(f"Measured 2-CDB IPC      : {measured_ipc_2cdb:.6f} (11/23)")
print(f"2-CDB Ceiling Achieved  : {pct_2cdb:.2f}%")
