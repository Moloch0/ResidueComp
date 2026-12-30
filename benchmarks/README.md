# ResComp benchmarks

[Benchmark results and optimization notes (中文)](report.md)

The benchmark calls [`rescomp::count_pairs`](../doc/algorithm.md) directly.
It accepts the CSV path, row limit, thread count and rational threshold. The
output identifies the scan as `algorithm=blocked`.

## AFPDB timing

Run from the ResidueComp root with `CSV_PATH` set to the AFPDB CSV. These examples
use the thread binding and strict threshold from section 5 of the report.

```bash
export OMP_PLACES=cores OMP_PROC_BIND=spread OMP_DYNAMIC=false
/usr/bin/time -v build/rescomp_benchmark "$CSV_PATH" 1000000 48 4 5
/usr/bin/time -v build/rescomp_benchmark "$CSV_PATH" 10670250 48 4 5
```

For an AVX2 build on the same host, keep the OpenMP settings above.

```bash
cmake -S . -B build-avx2 -DCMAKE_BUILD_TYPE=Release -DRESCOMP_NATIVE_ARCH=OFF \
    -DCMAKE_CXX_FLAGS_RELEASE='-O3 -DNDEBUG -march=native -mno-avx512f'
cmake --build build-avx2 --parallel 4
/usr/bin/time -v build-avx2/rescomp_benchmark "$CSV_PATH" 1000000 48 4 5
```

## CSV prefix benchmarks

`run_prefix_benchmarks.sh` runs `blocked` on the first 10,000, 100,000, and
1,000,000 CSV records. Each individual size has a hard 60-second wall-clock limit;
the script stops before the next size if a run times out.

```bash
./benchmarks/run_prefix_benchmarks.sh /path/to/overall_deduplicated_df.csv
```

The default composition threshold is strict `> 4/5`. Logs are written to
`benchmarks/results/similarity_<numerator>_<denominator>_blocked/<row-count>.log`.

