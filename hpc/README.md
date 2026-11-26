# Sharanga deployment

Use a Sharanga login with an active Slurm association for this project on `compute`. Verify the host key through the institute's approved process and keep the private key on the client. Confirm the compute-node rules in the [Sharanga documentation](https://sharanga.hpc.bits-hyderabad.ac.in/docs/).

Connect with your verified SSH configuration or use `ssh -i PATH_TO_LOCAL_KEY USER@HOST` and `scp -i PATH_TO_LOCAL_KEY` from your workstation. Use the dedicated `~/LigraPlus-Project13` directory. Transfer the project sources and any downloaded datasets, or clone the published repository there. Compile on the login node. Build the test executables without invoking them.

```sh
cd ~/LigraPlus-Project13
make -j2 all build/test_codec build/test_bfs
python3 scripts/generate_graphs.py
sinfo -p compute
sacctmgr -n -P show assoc where user="$(id -un)" format=Cluster,Account,Partition,QOS
sbatch --test-only hpc/smoke_test.sbatch
sbatch --test-only hpc/benchmark.sbatch
smoke=$(sbatch --parsable hpc/smoke_test.sbatch)
four=$(sbatch --parsable --dependency=afterok:"$smoke" hpc/benchmark.sbatch)
sweep=$(sbatch --parsable --cpus-per-task=32 --dependency=afterok:"$smoke" hpc/benchmark.sbatch 4 8 16 32)
squeue -j "$smoke,$four,$sweep"
sacct -j "$smoke,$four,$sweep" --format=JobID,JobName,State,ExitCode,Elapsed,AllocCPUS,NodeList,MaxRSS
```

The sweep uses one node and runs each thread count in its own CPU-bound step. Use the 4-thread result from that sweep for same-node scalability. Transfer `results/hpc-raw/JOBID` and the matching Slurm logs to the workstation after Slurm reports completion. Analyze the raw directory with `scripts/plot_results.py`. Use a separate Slurm job to run sanitizer test binaries if desired. The account's existing association must allow the compute partition before submission can succeed.

## Project run status

On 26 November 2026, Sharanga accepted SSH and compiled the CLI and both tests on the login node with GCC 8.5. Slurm rejected the smoke and benchmark validation and the smoke submission with `Invalid account or account/partition combination specified`. The account was associated only with the NLP GPU course partition. Slurm assigned zero job IDs, and no benchmark executable ran on Sharanga. The project continued with the authorized non-Sharanga fallback.
