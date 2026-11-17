param(
    [ValidateSet('Initial', 'Final')]
    [string]$Protocol = 'Initial',
    [string]$Corpus = 'testing files/test-500MB.txt',
    [long[]]$Sizes = @(100000000, 200000000, 500000000),
    [ValidateSet('v0', 'v1', 'v2', 'v3', 'v4', 'v5')]
    [string[]]$Variants = @('v0', 'v1', 'v2', 'v3', 'v4', 'v5'),
    [ValidateSet(16, 32, 64)]
    [int]$PrefetchDistance = 32,
    [string]$ResultsDirectory = '',
    [switch]$Execute,
    [switch]$SkipBuild,
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$corpusPath = [System.IO.Path]::GetFullPath((Join-Path $root $Corpus))
if (-not (Test-Path -LiteralPath $corpusPath -PathType Leaf)) {
    throw "Corpus not found: $corpusPath"
}

$warmups = if ($Protocol -eq 'Final') { 2 } else { 1 }
$repeats = if ($Protocol -eq 'Final') { 10 } else { 3 }
$suffixBuildsPerInvocation = 2 * ($warmups + $repeats) + 2
$invocations = $Variants.Count * $Sizes.Count
$largestSize = ($Sizes | Measure-Object -Maximum).Maximum
$corpusBytes = (Get-Item -LiteralPath $corpusPath).Length
if ($largestSize -gt $corpusBytes) {
    throw "Corpus has $corpusBytes bytes, but $largestSize bytes were requested."
}

Write-Host "Protocol: $Protocol ($warmups warmup, $repeats timed runs)"
Write-Host "Variants: $($Variants -join ', ')"
Write-Host "Sizes (decimal bytes): $($Sizes -join ', ')"
Write-Host "Benchmark invocations: $invocations"
Write-Host "Expensive suffix-array constructions per invocation: $suffixBuildsPerInvocation"
Write-Host "Expected suffix-array constructions: $($invocations * $suffixBuildsPerInvocation)"
if (-not $Execute) {
    Write-Host 'Dry run only. Add -Execute to build, test and benchmark.'
    exit 0
}

if ([string]::IsNullOrWhiteSpace($ResultsDirectory)) {
    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $ResultsDirectory = Join-Path $root "build/optimization-results/$stamp-$($Protocol.ToLowerInvariant())"
} elseif (-not [System.IO.Path]::IsPathRooted($ResultsDirectory)) {
    $ResultsDirectory = Join-Path $root $ResultsDirectory
}
New-Item -ItemType Directory -Force -Path $ResultsDirectory | Out-Null

$variantConfig = @{
    v0 = @{ Unroll = 1;  Prefetch = 0 }
    v1 = @{ Unroll = 16; Prefetch = 0 }
    v2 = @{ Unroll = 32; Prefetch = 0 }
    v3 = @{ Unroll = 1;  Prefetch = $PrefetchDistance }
    v4 = @{ Unroll = 16; Prefetch = $PrefetchDistance }
    v5 = @{ Unroll = 32; Prefetch = $PrefetchDistance }
}

if (-not $SkipBuild) {
    foreach ($variant in $Variants) {
        $config = $variantConfig[$variant]
        & cmake --preset $variant `
            "-DFM_INDEX_UNROLL_FACTOR=$($config.Unroll)" `
            "-DFM_INDEX_PREFETCH_DISTANCE=$($config.Prefetch)"
        if ($LASTEXITCODE -ne 0) { throw "Configure failed for $variant" }
        & cmake --build --preset $variant --parallel
        if ($LASTEXITCODE -ne 0) { throw "Build failed for $variant" }
        if (-not $SkipTests) {
            & ctest --preset $variant
            if ($LASTEXITCODE -ne 0) { throw "Tests failed for $variant" }
        }
    }
}

$metadata = [ordered]@{
    Timestamp = (Get-Date).ToString('o')
    Protocol = $Protocol
    Warmups = $warmups
    Repeats = $repeats
    SizesBytes = $Sizes
    Corpus = $corpusPath
    CorpusBytes = $corpusBytes
    CorpusSha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $corpusPath).Hash
    Processor = (Get-CimInstance Win32_Processor | Select-Object -First 1 Name, NumberOfCores, NumberOfLogicalProcessors, MaxClockSpeed)
    Memory = (Get-CimInstance Win32_ComputerSystem | Select-Object TotalPhysicalMemory)
    Compiler = (& g++ --version | Select-Object -First 1)
    CMake = (& cmake --version | Select-Object -First 1)
    GitCommit = (& git -C $root rev-parse HEAD)
    GitStatus = (& git -C $root status --short)
    Variants = $Variants
    PrefetchDistance = $PrefetchDistance
}
$metadata | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $ResultsDirectory 'environment.json')

$measurements = [System.Collections.Generic.List[object]]::new()
$runs = [System.Collections.Generic.List[object]]::new()
$skipped = [System.Collections.Generic.List[object]]::new()
foreach ($variant in $Variants) {
    $config = $variantConfig[$variant]
    $executable = Join-Path $root "build/$variant/benchmark.exe"
    foreach ($size in $Sizes) {
        $freeBytes = [long](Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory * 1KB
        $estimatedPeak = 30L * $size
        if ($freeBytes -lt $estimatedPeak + 2GB) {
            $skipped.Add([pscustomobject]@{
                Variant = $variant; TextBytes = $size; Reason = 'Insufficient free RAM';
                FreeBytes = $freeBytes; EstimatedPeakBytes = $estimatedPeak
            })
            Write-Warning "Skipping $variant/${size}: estimated peak plus reserve exceeds free RAM."
            continue
        }

        $caseDirectory = Join-Path $ResultsDirectory "$variant-$size"
        New-Item -ItemType Directory -Force -Path $caseDirectory | Out-Null
        $summaryPath = Join-Path $caseDirectory 'time.tsv'
        $runsPath = Join-Path $caseDirectory 'runs.tsv'
        $logPath = Join-Path $caseDirectory 'console.log'
        if ((Test-Path -LiteralPath $summaryPath) -and (Test-Path -LiteralPath $runsPath)) {
            Write-Host "Reusing $variant, $size bytes from $caseDirectory"
        } else {
            Write-Host "Running $variant, $size bytes..."
            & $executable --timing-only --text-file $corpusPath --min $size --max $size `
                --patterns '4,16,32,128' --warmups $warmups --repeats $repeats `
                --report-tsv $summaryPath --runs-report-tsv $runsPath *> $logPath
            if ($LASTEXITCODE -ne 0) { throw "Benchmark failed for $variant/$size; see $logPath" }
        }

        foreach ($row in (Import-Csv -Delimiter "`t" -LiteralPath $summaryPath)) {
            $measurements.Add([pscustomobject]@{
                Variant = $variant; Unroll = $config.Unroll; PrefetchDistance = $config.Prefetch
                Dataset = $row.Dataset; TextBytes = [long]$row.TextBytes; Operation = $row.Operation
                PatternBytes = [int]$row.PatternBytes; HitClass = $row.HitClass; Unit = $row.Unit
                Median = [double]$row.Median; Minimum = [double]$row.Minimum; Maximum = [double]$row.Maximum
            })
        }
        foreach ($row in (Import-Csv -Delimiter "`t" -LiteralPath $runsPath)) {
            $runs.Add([pscustomobject]@{
                Variant = $variant; TextBytes = [long]$row.TextBytes; Operation = $row.Operation
                PatternBytes = [int]$row.PatternBytes; HitClass = $row.HitClass
                Run = [int]$row.Run; Unit = $row.Unit; Value = [double]$row.Value
            })
        }
    }
}

$baseline = @{}
foreach ($row in $measurements | Where-Object Variant -eq 'v0') {
    $key = "$($row.TextBytes)|$($row.Operation)|$($row.PatternBytes)|$($row.HitClass)"
    $baseline[$key] = $row.Median
}
$final = foreach ($row in $measurements) {
    $key = "$($row.TextBytes)|$($row.Operation)|$($row.PatternBytes)|$($row.HitClass)"
    $base = $baseline[$key]
    $samples = @($runs | Where-Object {
        $_.Variant -eq $row.Variant -and $_.TextBytes -eq $row.TextBytes -and
        $_.Operation -eq $row.Operation -and $_.PatternBytes -eq $row.PatternBytes -and
        $_.HitClass -eq $row.HitClass
    } | ForEach-Object Value)
    $mean = if ($samples.Count) { ($samples | Measure-Object -Average).Average } else { [double]::NaN }
    $variance = if ($samples.Count -gt 1) {
        ($samples | ForEach-Object { [math]::Pow($_ - $mean, 2) } | Measure-Object -Sum).Sum / ($samples.Count - 1)
    } else { 0.0 }
    [pscustomobject]@{
        Variant = $row.Variant; Unroll = $row.Unroll; PrefetchDistance = $row.PrefetchDistance
        TextBytes = $row.TextBytes; Operation = $row.Operation; PatternBytes = $row.PatternBytes
        HitClass = $row.HitClass; Unit = $row.Unit; Median = $row.Median
        Minimum = $row.Minimum; Maximum = $row.Maximum; StandardDeviation = [math]::Sqrt($variance)
        BaselineMedian = $base
        Speedup = if ($base -and $row.Median) { $base / $row.Median } else { [double]::NaN }
        TimeReductionPercent = if ($base) { 100.0 * ($base - $row.Median) / $base } else { [double]::NaN }
    }
}
$final | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $ResultsDirectory 'summary.csv')
$runs | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $ResultsDirectory 'individual-runs.csv')
$skipped | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $ResultsDirectory 'skipped.csv')
Write-Host "Results: $ResultsDirectory"
