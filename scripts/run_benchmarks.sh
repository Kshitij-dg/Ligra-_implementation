#!/usr/bin/env bash
set -euo pipefail
out=${1:?usage: run_benchmarks.sh OUTPUT THREADS [TRIALS]}
threads=${2:?thread count required}
trials=${3:-5}
bin=${LIGRAPLUS_BIN:-./build/ligraplus}
mkdir -p "$out"
export OMP_DYNAMIC=FALSE OMP_NUM_THREADS="$threads"
export OMP_PROC_BIND=${OMP_PROC_BIND:-close} OMP_PLACES=${OMP_PLACES:-cores}

{
  date -u
  uname -srv
  if command -v lscpu >/dev/null; then lscpu; fi
  if command -v taskset >/dev/null; then taskset -pc "$$"; fi
  g++ --version
  python3 --version
  env | sort | sed -n '/^OMP_/p'
  make -s build-info
  printf 'Slurm job=%s node=%s trials=%s\n' "${SLURM_JOB_ID:-local}" "$(hostname)" "$trials"
} >"$out/environment.txt"

cp data/generated/manifest.csv "$out/synthetic-manifest.csv"
inputs=(data/generated/hub-65536.txt data/generated/local-32768.txt data/generated/local-131072.txt)
for path in data/downloads/soc-Epinions1.txt data/downloads/Email-Enron.txt data/downloads/web-Google.txt; do
  if [[ -f "$path" ]]; then inputs+=("$path"); fi
done
sha256sum "${inputs[@]}" >"$out/graph-sha256.txt"
for path in data/downloads/*.gz; do
  if [[ -f "$path" ]]; then sha256sum "$path" >>"$out/graph-sha256.txt"; fi
done

scratch=$(mktemp -d "${TMPDIR:-/tmp}/ligraplus.XXXXXXXX")
trap 'rm -f -- "$scratch/probe.lpg"; rmdir -- "$scratch"' EXIT
echo 'dataset,threads,chunk,representation,source,reached,levels,bfs_ms,graph_bytes,bfs_aux_bytes,process_peak_rss_bytes' >"$out/isolated-memory.csv"
probe() {
  local dataset=$1 chunk=$2 mode=$3 path=$4 source=$5 line
  line=$("$bin" memory "$mode" "$path" "$source" "$threads")
  awk -v graph="$dataset" -v width="$chunk" '
    {for (i=1;i<=NF;i++) {split($i,p,"="); a[p[1]]=p[2]}
      printf "%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s\n", graph,a["threads"],width,a["representation"],
        a["source"],a["reached"],a["levels"],a["bfs_ms"],a["graph_bytes"],a["bfs_aux_bytes"],a["process_peak_rss_bytes"]}' \
    <<<"$line" >>"$out/isolated-memory.csv"
}
for graph in "${inputs[@]}"; do
  name=$(basename "$graph")
  source=0
  # Source 0 is absent in the standard Enron release.
  if [[ $name == Email-Enron.txt ]]; then
    source=$(awk '!/^#/ && NF {print $1; exit}' "$graph")
  fi
  printf '%s with %s threads\n' "$name" "$threads"
  "$bin" benchmark "$graph" "$source" "$threads" "$trials" "$out/${name%.txt}.csv"
  probe "$name" -1 csr "$graph" "$source"
  for chunk in 0 4096 1024 256 128; do
    "$bin" encode "$graph" "$scratch/probe.lpg" "$chunk" >/dev/null
    probe "$name" "$chunk" compressed "$scratch/probe.lpg" "$source"
  done
done
