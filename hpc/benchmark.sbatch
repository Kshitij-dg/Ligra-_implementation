#!/usr/bin/env bash
#SBATCH --job-name=ligraplus_bfs
#SBATCH --partition=compute
#SBATCH --nodes=1
#SBATCH --ntasks=1
#SBATCH --cpus-per-task=4
#SBATCH --mem=4G
#SBATCH --time=00:30:00
#SBATCH --output=slurm-%j.out
#SBATCH --error=slurm-%j.err

set -euo pipefail
cd "${SLURM_SUBMIT_DIR:?}"
export OMP_PROC_BIND=close OMP_PLACES=cores OMP_DYNAMIC=FALSE
allocated=${SLURM_CPUS_PER_TASK:?}
threads_list=("$@")
if [[ ${#threads_list[@]} == 0 ]]; then threads_list=("$allocated"); fi
for threads in "${threads_list[@]}"; do
  if (( threads < 4 || threads % 4 || threads > allocated )); then
    echo "Invalid thread count $threads for allocation of $allocated CPUs" >&2
    exit 2
  fi
  export OMP_NUM_THREADS="$threads"
  srun --exact --ntasks=1 --cpus-per-task="$threads" --cpu-bind=cores \
    ./scripts/run_benchmarks.sh "results/hpc-raw/$SLURM_JOB_ID/t$threads" "$threads" 5
done
