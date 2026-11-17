# FM-index unrolling and prefetch experiments

## Scope and preserved baseline

The experiment preserves SA-IS, byte-packed BWT rank storage, SSE2 rank counting, `rank_pair`, and four-way histograms. V0 compiles the original one-vector `count_equal` loop and original scalar BWT loop. V1-V5 change only compile-time unrolling and/or software prefetch.

Manual optimization was limited to two justified loops:

1. `count_equal`: U16/U32 expand 16 or 32 SSE2 vector iterations (256/512 bytes), use four independent accumulators, then handle four-vector, single-vector and masked-byte remainders. The non-SSE2 fallback expands 16/32 scalar iterations and retains a scalar tail.
2. BWT construction: U16/U32 expand 16/32 rows. Prefetch variants issue `_mm_prefetch(..., _MM_HINT_T0)` for the irregular text byte selected by a suffix-array row 32 iterations ahead.

SA-IS was not manually unrolled. S/L classification has a reverse loop-carried dependency, while induced sorting can write future `sa` entries; reordering those iterations risks changing the algorithm. Prefetch based on a future induced-sort entry is also unreliable because that entry may not yet have its final value. C-table and rank construction already use four independent histograms and were not expanded further without profiling evidence.

## Methodology

- Machine: Intel Core i7-1355U, 10 cores/12 logical processors, 16,852,705,280 bytes RAM.
- Compiler: GCC 14.2.0 (MSYS2), CMake 3.29.2, Ninja 1.12.0, Release build.
- Corpus: `testing files/test-500MB.txt`, exactly 500,000,000 bytes, SHA-256 `F0BA170D5D1FBA613DF7A6CFA77984CC401CD63B4918F83DEB9F126EAA0651D6`.
- Initial protocol: one warmup and three retained runs.
- Sizes are decimal bytes, not MiB.
- Reported speedup is `T_baseline / T_variant`; reduction is `(T_baseline - T_variant) / T_baseline * 100`.

Raw outputs are under `build/optimization-results/`. The 200 MB baseline was repeated because its first isolated phase run suffered severe system interference; the stable rerun is used below. Both datasets remain available.

## 100 MB initial results

### Complete FM-index construction

| Variant | Median (ms) | SD (ms) | Speedup | Reduction |
|---|---:|---:|---:|---:|
| V0 | 3102.68 | 30.49 | 1.000 | 0.00% |
| V1 | 3125.21 | 17.39 | 0.993 | -0.73% |
| V2 | 3118.65 | 55.04 | 0.995 | -0.51% |
| V3 | 3115.60 | 38.09 | 0.996 | -0.42% |
| V4 | 3122.20 | 33.82 | 0.994 | -0.63% |
| V5 | 3084.69 | 43.65 | 1.006 | 0.58% |

The end-to-end differences are smaller than run-to-run variability. No meaningful total-construction win can be claimed at 100 MB.

### BWT construction

| Variant | Median (ms) | SD (ms) | Speedup | Reduction |
|---|---:|---:|---:|---:|
| V0 | 225.89 | 2.63 | 1.000 | 0.00% |
| V1 | 215.30 | 7.00 | 1.049 | 4.69% |
| V2 | 193.58 | 12.69 | 1.167 | 14.30% |
| V3 | 204.29 | 2.96 | 1.106 | 9.56% |
| V4 | 209.69 | 4.35 | 1.077 | 7.17% |
| V5 | 197.70 | 3.89 | 1.143 | 12.48% |

U32 gives the best BWT median. Prefetch helps BWT, but combining it with U32 is slightly slower than U32 alone, consistent with extra prefetch instructions and hardware prefetch/cache effects.

## Prefetch-distance tuning at 100 MB

| Distance | BWT median (ms) | SD (ms) |
|---:|---:|---:|
| 16 | 208.34 | 5.26 |
| 32 | 204.29 | 2.96 |
| 64 | 202.98 | 9.46 |

D64 has a 1.31 ms lower median than D32 but more than three times its standard deviation. D32 is retained as the stable experimental distance. This choice should be retested on the target laboratory machine.

## 200 MB initial results

The stable repeated V0 baseline is 6326.82 ms for full construction and 442.67 ms for BWT. Variant runs are compared with that baseline.

| Variant | FM-index median (ms) | Total speedup | Total reduction | BWT median (ms) | BWT speedup | BWT reduction |
|---|---:|---:|---:|---:|---:|---:|
| V1 | 6193.63 | 1.022 | 2.11% | 411.91 | 1.075 | 6.95% |
| V2 | 6537.34 | 0.968 | -3.33% | 401.14 | 1.104 | 9.38% |
| V3 | 6349.09 | 0.997 | -0.35% | 424.89 | 1.042 | 4.02% |
| V4 | 6254.34 | 1.012 | 1.15% | 402.79 | 1.099 | 9.01% |
| V5 | 6240.74 | 1.014 | 1.36% | 426.36 | 1.038 | 3.68% |

V1 has the best observed total median at 200 MB, while V2/V4 are best for isolated BWT. The spread is still small relative to mobile-CPU frequency and thermal variation, so final 2/10 runs should decide the deployment choice.

The first V0/200 MB attempt is excluded from speedups: isolated suffix-array runs were 10.82 s, 12.40 s and 6.90 s while full FM-index construction remained around 6.42 s. That inconsistency is evidence of external interference, not a 2x optimization.

## 100 MB final 2/10 check

The final protocol was run for V0 and the two initial end-to-end candidates V1/V5.

| Variant | FM-index median (ms) | SD (ms) | Speedup | Reduction | BWT median (ms) | BWT speedup |
|---|---:|---:|---:|---:|---:|---:|
| V0 | 3031.65 | 34.04 | 1.000 | 0.00% | 229.27 | 1.000 |
| V1 | 3093.84 | 44.07 | 0.980 | -2.05% | 245.72 | 0.933 |
| V5 | 3594.76 | 102.12 | 0.843 | -18.57% | 213.93 | 1.072 |

V0 is the fastest complete-index result. V5 still improves isolated BWT by 6.69%, but its unchanged suffix-array phase is 23.10% slower than V0 (3376.57 ms versus 2742.93 ms). That unrelated movement demonstrates thermal/frequency drift across the sequential run order, so the full V5 regression cannot be attributed entirely to its BWT/rank changes. A stronger laboratory experiment should interleave or randomize variant order, pin power policy, allow cooldowns and repeat the whole matrix on AC power.

The final rank medians are 0.0573 us/query for V0, 0.0727 for V1 and 0.0728 for V5. With checkpoint spacing 256, rank scans at most 255 bytes (15 complete SSE vectors), so the 16/32-vector main unrolled body does not execute in the normal configuration. The extra remainder machinery therefore gives no benefit here. Larger checkpoint spacing is required to study that main body independently.

## 500 MB and 1 GB

No new 500 MB or 1 GB timings were produced on this machine. The 500 MB experiment was explicitly skipped for every variant because the estimated 15 GB working set plus a 2 GiB safety reserve exceeded available RAM. Running it would risk swap and invalidate the comparison. The supplied automation will run these sizes on a machine with sufficient free memory.

## Historical VTune reference

The earlier report records VTune Elapsed Time after the previous optimization stage:

| Input | Hotspots elapsed time |
|---|---:|
| 100 MB | 4.235 s |
| 200 MB | 8.239 s |
| 500 MB | 17.294 s |
| 1 GB | 41.267 s |

These are profiler elapsed times, not isolated benchmark medians. They are retained only as historical context and are not used to compute the speedups above.

## Correctness and tooling

All six Release configurations pass all 11 CTest tests. Focused rank tests cover 15/16/17 and 31/32/33 byte boundaries, 31/32 SIMD-vector groups, 255-vector widening batches, multiple batches, tails and sentinel correction. A separate build with SSE2 disabled validates the scalar fallback.

The benchmark now supports:

- `--timing-only` to avoid a second heap-measurement pass;
- `--runs-report-tsv` to retain every individual timing sample;
- deterministic V0-V5 presets;
- resumable PowerShell automation with environment metadata, standard deviation, speedup and swap protection.

Intel VTune is not installed on the measurement machine, so no new instruction/CPI/cache metrics are claimed. Exact Hotspots and Microarchitecture Exploration commands are in `BENCHMARK_INSTRUCTIONS.md`.

## Recommendation

- Keep V0 as the recommended complete FM-index build: the final 2/10 comparison did not establish an end-to-end improvement.
- Use V2 only as an experimental isolated-BWT candidate; it produced the clearest phase-level initial gain, but needs an interleaved final rerun before adoption.
- Keep V0 as the reference build and do not enable software prefetch unconditionally on other CPUs without retesting.

For a presentation: the experiment isolated compile-time U16/U32 and software-prefetch variants without changing the FM-index algorithm. U32 materially accelerated irregular BWT construction in the initial run, prefetch helped but was less stable, and no reliable total-index win survived the final check because unchanged SA-IS dominates and the laptop exhibited frequency/thermal drift.

