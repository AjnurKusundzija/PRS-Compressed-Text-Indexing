# FM-index optimization benchmark instructions

## Experimental variants

All variants use the same serial FM-index algorithm, data representation, compiler and Release flags.

| Variant | Unroll | BWT prefetch distance |
|---|---:|---:|
| V0 (`v0`) | 1 (baseline) | 0 |
| V1 (`v1`) | 16 | 0 |
| V2 (`v2`) | 32 | 0 |
| V3 (`v3`) | 1 | 32 rows |
| V4 (`v4`) | 16 | 32 rows |
| V5 (`v5`) | 32 | 32 rows |

The configuration is compile-time only. There is no optimization-selection branch in a timed loop.

## Inputs and units

The supplied corpora are exactly 500,000,000 and 1,000,000,000 bytes. The experiment sizes below are decimal MB:

- 100 MB = 100,000,000 bytes
- 200 MB = 200,000,000 bytes
- 500 MB = 500,000,000 bytes

The benchmark reads exact file prefixes and never repeats the file. The current 500 MB corpus SHA-256 is recorded automatically in `environment.json`.

## Build and correctness tests

From PowerShell in the repository root:

```powershell
foreach ($v in 'v0','v1','v2','v3','v4','v5') {
    cmake --preset $v
    cmake --build --preset $v --parallel
    ctest --preset $v
}
```

Each preset uses `CMAKE_BUILD_TYPE=Release`, GCC and `BUILD_TESTING=ON`.

## Preview the workload

The automation script is a dry run unless `-Execute` is supplied. It prints the number of benchmark invocations and expensive suffix-array constructions first:

```powershell
.\scripts\benchmark_variants.ps1
```

Initial tuning protocol (`--warmups 1 --repeats 3`):

```powershell
.\scripts\benchmark_variants.ps1 -Protocol Initial -Execute
```

Final protocol (`--warmups 2 --repeats 10`):

```powershell
.\scripts\benchmark_variants.ps1 -Protocol Final -Execute
```

The script tests 100, 200 and 500 million bytes by default. Before every invocation it estimates a 30 B/B peak working set and requires an additional 2 GiB reserve. Unsafe cases are written to `skipped.csv` instead of being run with swap.

Use a restricted matrix when appropriate:

```powershell
.\scripts\benchmark_variants.ps1 -Protocol Final -Sizes 100000000 `
    -Variants v0,v5 -Execute
```

When passing arrays from another `powershell.exe`, use:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -Command `
  "& { .\scripts\benchmark_variants.ps1 -Sizes @(100000000,200000000) -Variants @('v0','v5') -Execute }"
```

Completed cases are reused when the same `-ResultsDirectory` already contains `time.tsv` and `runs.tsv`, so an interrupted aggregation does not repeat expensive measurements.

## Prefetch-distance tuning

Tune the prefetch-only variant on 100 MB before fixing the combined variants:

```powershell
foreach ($distance in 16,32,64) {
    powershell -NoProfile -ExecutionPolicy Bypass -Command `
      "& { .\scripts\benchmark_variants.ps1 -Sizes @(100000000) -Variants @('v3') -PrefetchDistance $distance -Execute -ResultsDirectory 'build/optimization-results/prefetch-$distance' }"
}
```

Distance means BWT rows ahead. The code validates the future suffix-array value before forming a text address. Sequential arrays are left to the hardware prefetcher; software prefetch targets only the irregular `text[suffix_array[row]-1]` access.

## Output files

Each result directory contains:

- `summary.csv`: median, minimum, maximum, sample standard deviation, V0 speedup and time reduction;
- `individual-runs.csv`: every retained timed run;
- `skipped.csv`: cases omitted because of RAM limits;
- `environment.json`: CPU, RAM, compiler, Git state, parameters and corpus hash;
- one case directory per variant/size with native benchmark TSV files and console log.

The benchmark uses `std::chrono::steady_clock`. Input preparation, result observation and build-result destruction are outside timed regions. `--timing-only` prevents an unrelated heap-measurement pass from doubling large experiments.

## Direct benchmark command

Example for one V5 100 MB run:

```powershell
.\build\v5\benchmark.exe --timing-only `
    --text-file ".\testing files\test-500MB.txt" `
    --min 100000000 --max 100000000 --patterns 4,16,32,128 `
    --warmups 1 --repeats 3 `
    --report-tsv build\v5-100m.tsv `
    --runs-report-tsv build\v5-100m-runs.tsv
```

## Intel VTune

VTune was not installed on the development machine used for the current results. On a machine with VTune in `PATH`, first build V0 and the selected optimized preset, then run:

```powershell
vtune -collect hotspots -result-dir build\vtune\v0-hotspots -- `
  .\build\v0\benchmark.exe --timing-only --text-file ".\testing files\test-500MB.txt" `
  --min 100000000 --max 100000000 --patterns 4 --warmups 1 --repeats 3

vtune -collect uarch-exploration -result-dir build\vtune\v0-uarch -- `
  .\build\v0\benchmark.exe --timing-only --text-file ".\testing files\test-500MB.txt" `
  --min 100000000 --max 100000000 --patterns 4 --warmups 1 --repeats 3
```

Repeat with `v5` (or the empirically selected variant) and distinct result directories. Compare Elapsed/CPU Time, instructions, CPI, Retiring, Front-End Bound, Back-End Bound, Memory Bound, DRAM Bound and cache misses. Do not directly compare VTune elapsed time with the benchmark's isolated phase medians.

