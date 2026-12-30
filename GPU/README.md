# Vulkan FM-index

Use the vulkan-debug or vulkan-release preset with the Vulkan SDK, Ninja,
MSYS2 UCRT64 and Git. CMake fetches Kompute v0.9.0, fmt and Vulkan headers.
The build compiles adapted copies of four dependency files for command and
timestamp reuse, error reporting, coherent memory selection and push constant
cleanup. Keep the generated SPIR-V in the build directory. The executable
resolves that directory independently of its working directory.

GpuFMIndex accepts text, spacing and an optional GpuContext. A context owns a
single compute queue. Serialize calls on it, including calls from different
indexes sharing that context. The device option accepts the ordinal printed
on stderr. The default prefers Iris Xe. The 128-thread default, eDevice mode
and 65536-hit threshold are provisional. Both modes require coherent host
memory. Cached mappings are preferred. Only eDevice uses staging for I/O.
Scratch uses device-local storage. Heap budgets are sampled at context
creation and the allocator reserves 25 percent headroom. The pool estimate
counts tensor bytes including staging, excluding alignment and driver costs.

## CLI comparison

From the repository root with UCRT64 first in PATH, build release, omp-release
and vulkan-release before running Node.js.

    node GPU/benchmarks/compare.mjs quick
    node GPU/benchmarks/compare.mjs full
    build/vulkan-release/GPU/gpu_benchmark.exe random 1048576 eDevice 256 -1 65536

The script accepts optional device ordinal and gather threshold after the
profile. It links the same measurement source against each CPU preset's
static library. OMP_NUM_THREADS defaults to 6. Quick runs 1 KiB, 64 KiB and
1 MiB. Full adds intermediate powers of four and rows for 10, 100, 500 and
1024 MiB. FM_MAX_MIB defaults to 10 and can be raised to 100 on machines
with sufficient memory and time. Larger workloads exceed the local safe
comparison budget. Each child has a 180 second timeout. Inspect build/quick.csv
or build/full.csv and the corresponding .log for device properties.

Datasets reproduce benchmark_runner.cpp's fixed paragraph, repeated sequence
and eight-letter random generator. Queries alternate four sampled 12-byte
substrings with misses. Count uses 512 patterns and locate uses eight to
bound repetitive results. Single queries use the first sample. Direct
overlapping string searches provide expected counts and sorted positions
outside timing. All measured operations use the median of three repetitions
after warmup. Wall timings include required synchronization and transfers.
Query throughput uses input pattern bytes. Build and RLE use text bytes.

- setup creates a new context. fresh_build uses a new set of tensors and
  pipelines. allocation is the allocation portion of fresh_build.
- build measures query-ready construction with a reused context and pool.
  build+rle adds independent run extraction to each timed build. The suffix,
  bwt and rank stage times include internal control transfers. upload and
  download measure explicit synchronization calls across construction, so
  these rows overlap stage times. Host mode has no explicit copies.
- gpu_ms sums timestamp intervals for completed command buffers including
  barriers and copies. Empty fields denote unavailable or inapplicable values.
  Speedup compares matching serial wall medians. locate_many includes host
  sorting in both hybrid paths. pool_peak_bytes is per process.


## GPU V2

See [V2.md](V2.md) for the GPU-only query path, construction algorithms,
tests, measured comparisons and limitations. Select Version::V2 explicitly.
The original API defaults to V1. To compare both GPU versions in one run,
use the same build presets and pass the final argument shown below.

    node GPU/benchmarks/compare.mjs quick -1 65536 both
    node GPU/benchmarks/compare.mjs full -1 65536 both

[Glavni vodič za V1, V2 i V3](IMPLEMENTACIJA_GPU.md)
