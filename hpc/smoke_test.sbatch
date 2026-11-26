#!/usr/bin/env bash
#SBATCH --job-name=ligraplus_smoke
#SBATCH --partition=compute
#SBATCH --nodes=1
#SBATCH --ntasks=1
#SBATCH --cpus-per-task=4
#SBATCH --mem=2G
#SBATCH --time=00:10:00
#SBATCH --output=slurm-%j.out
#SBATCH --error=slurm-%j.err

set -euo pipefail
cd "${SLURM_SUBMIT_DIR:?}"
export OMP_NUM_THREADS="$SLURM_CPUS_PER_TASK" OMP_PROC_BIND=close OMP_PLACES=cores OMP_DYNAMIC=FALSE
srun --cpu-bind=cores ./build/test_codec
srun --cpu-bind=cores ./build/test_bfs
srun --cpu-bind=cores ./scripts/run_demo.sh --quick
