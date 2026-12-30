#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 5 ]]; then
    echo "Usage: $0 CSV_PATH [BINARY=../build/rescomp_benchmark] [THREADS=48] [SIM_NUM=4] [SIM_DEN=5]" >&2
    exit 2
fi

csv_path=$1
script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
binary=${2:-"${script_dir}/../build/rescomp_benchmark"}
threads=${3:-48}
similarity_numerator=${4:-4}
similarity_denominator=${5:-5}
result_dir="${script_dir}/results/similarity_${similarity_numerator}_${similarity_denominator}_blocked"
mkdir -p "${result_dir}"

for row_limit in 10000 100000 1000000; do
    log_path="${result_dir}/${row_limit}.log"
    echo "Running ${row_limit} rows"
    set +e
    /usr/bin/timeout --signal=TERM --kill-after=5s 60s \
        /usr/bin/time -v \
        "${binary}" "${csv_path}" "${row_limit}" "${threads}" \
        "${similarity_numerator}" "${similarity_denominator}" \
        2>&1 | tee "${log_path}"
    status=${PIPESTATUS[0]}
    set -e
    if [[ ${status} -eq 124 || ${status} -eq 137 ]]; then
        echo "Stopped after ${row_limit} rows exceeded the 60-second limit." >&2
        exit 0
    fi
    if [[ ${status} -ne 0 ]]; then
        echo "Benchmark failed at ${row_limit} rows with status ${status}." >&2
        exit "${status}"
    fi
done

