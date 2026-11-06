# Run from PowerShell: .\benchmark.ps1 --min 1024 --max 4096 --pattern 4
[CmdletBinding()]
param(
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]] $BenchmarkArgs = @()
)

$ErrorActionPreference = 'Stop'
$culture = [System.Globalization.CultureInfo]::InvariantCulture

function Get-RowKey($row) {
    return "$($row.Dataset)|$($row.TextBytes)|$($row.Operation)|$($row.PatternBytes)|$($row.HitClass)"
}

function Format-Number($value) {
    return ([double]::Parse([string]$value, $culture)).ToString('0.000', $culture)
}

function Write-ReportTable($rows) {
    $items = @($rows)
    if ($items.Count -eq 0) {
        Write-Output '  No matching queries for this input.'
        return
    }
    $columns = @($items[0].PSObject.Properties.Name)
    $widths = @{}
    foreach ($column in $columns) {
        $widths[$column] = $column.Length
        foreach ($item in $items) {
            $widths[$column] = [Math]::Max($widths[$column], ([string]$item.$column).Length)
        }
    }
    $border = '+' + (($columns | ForEach-Object { '-' * ($widths[$_] + 4) }) -join '+') + '+'
    $header = '|' + (($columns | ForEach-Object { '  ' + $_.PadRight($widths[$_]) + '  ' }) -join '|') + '|'
    Write-Output $border
    Write-Output $header
    Write-Output $border
    $previousSize = $null
    foreach ($item in $items) {
        if ($null -ne $previousSize -and $previousSize -ne $item.'Text (B)') {
            Write-Output $border
        }
        $cells = foreach ($column in $columns) {
            $value = [string]$item.$column
            if ($column -in @('Dataset', 'Hit class')) {
                '  ' + $value.PadRight($widths[$column]) + '  '
            } else {
                '  ' + $value.PadLeft($widths[$column]) + '  '
            }
        }
        Write-Output ('|' + ($cells -join '|') + '|')
        $previousSize = $item.'Text (B)'
    }
    Write-Output $border
    Write-Output ''
}

function Show-Measurements($rows, [bool]$construction) {
    $display = foreach ($row in $rows) {
        $memory = $memoryByKey[(Get-RowKey $row)]
        $fields = [ordered]@{
            Dataset = $row.Dataset
            'Text (B)' = $row.TextBytes
        }
        if (-not $construction) {
            $fields['Pattern (B)'] = $row.PatternBytes
            $fields['Hits/query'] = $row.Hits
            $fields['Distinct'] = $row.Distinct
            $fields['Batch'] = $row.Batch
        }
        $fields["Median ($($row.Unit))"] = Format-Number $row.Median
        $fields["Min ($($row.Unit))"] = Format-Number $row.Minimum
        $fields["Max ($($row.Unit))"] = Format-Number $row.Maximum
        if ($construction) {
            $fields['Retained (MiB)'] = Format-Number ([double]$memory.RetainedBytes / 1MB)
            $fields['Peak (MiB)'] = Format-Number ([double]$memory.PeakBytes / 1MB)
            if ($row.Operation -eq 'FM-index') {
                $fields['Index/text (B/B)'] = Format-Number ([double]$memory.RetainedBytes / [double]$row.TextBytes)
            }
        } else {
            $fields['Retained (B)'] = if ($null -ne $memory) { $memory.RetainedBytes } else { '-' }
            $fields['Peak (B)'] = if ($null -ne $memory) { $memory.PeakBytes } else { '-' }
        }
        [pscustomobject]$fields
    }
    Write-ReportTable $display
}

Push-Location $PSScriptRoot
$originalPath = $env:Path
try {
    if ($BenchmarkArgs -contains '--report-tsv') {
        throw 'The combined runner manages --report-tsv automatically. Pass other benchmark options directly.'
    }
    if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
        foreach ($directory in @('C:\msys64\ucrt64\bin', 'C:\Strawberry\c\bin')) {
            if (Test-Path -LiteralPath (Join-Path $directory 'cmake.exe')) {
                $env:Path = "$directory;$env:Path"
                break
            }
        }
    }
    Write-Host 'Preparing Release benchmarks...'
    & cmake --preset release
    if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed.' }
    & cmake --build --preset release --target fm_index_benchmark fm_index_memory_benchmark
    if ($LASTEXITCODE -ne 0) { throw 'Benchmark build failed.' }

    $timingExe = Join-Path $PSScriptRoot 'build/release/fm_index_benchmark.exe'
    $memoryExe = Join-Path $PSScriptRoot 'build/release/fm_index_memory_benchmark.exe'
    if ($BenchmarkArgs -contains '--help') {
        Write-Output 'One command: .\benchmark.ps1 [benchmark options]. FM-index totals first, components below.'
        & $timingExe --help
        return
    }
    $runId = (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [guid]::NewGuid().ToString('N').Substring(0, 8)
    $resultDir = Join-Path $PSScriptRoot "build/benchmark-results/$runId"
    New-Item -ItemType Directory -Path $resultDir | Out-Null
    $timeReport = Join-Path $resultDir 'time.tsv'
    $memoryReport = Join-Path $resultDir 'memory.tsv'

    Write-Host 'Measuring time (standard allocator)...'
    & $timingExe @BenchmarkArgs --report-tsv $timeReport > (Join-Path $resultDir 'time.log')
    if ($LASTEXITCODE -ne 0) { throw 'Timing benchmark failed; no combined report was produced.' }
    Write-Host 'Measuring heap memory in a separate process...'
    & $memoryExe @BenchmarkArgs --report-tsv $memoryReport > (Join-Path $resultDir 'memory.log')
    if ($LASTEXITCODE -ne 0) { throw 'Memory benchmark failed; no combined report was produced.' }

    $timings = @(Import-Csv -LiteralPath $timeReport -Delimiter "`t")
    $memoryByKey = @{}
    foreach ($row in (Import-Csv -LiteralPath $memoryReport -Delimiter "`t")) {
        $memoryByKey[(Get-RowKey $row)] = $row
    }
    foreach ($row in $timings) {
        if (-not $memoryByKey.ContainsKey((Get-RowKey $row))) {
            throw "Missing memory result for $(Get-RowKey $row)"
        }
    }
    Write-Output "`nFM-INDEX - TOTAL MEASUREMENTS"
    Write-Output 'Construction time and retained/peak heap; B/B = retained heap / text bytes.'
    Show-Measurements @($timings | Where-Object Operation -eq 'FM-index') $true
    foreach ($operation in @('count()', 'locate()')) {
        Write-Output "FM-index $operation - complete public operation"
        Show-Measurements @($timings | Where-Object Operation -eq $operation) $false
    }

    Write-Output "`nINDIVIDUAL ALGORITHMS"
    foreach ($operation in @('suffix-array', 'BWT', 'C-table', 'checkpoint-rank', 'rank()', 'backward-search', 'extract+sort')) {
        Write-Output "--- $operation ---"
        $rows = @($timings | Where-Object Operation -eq $operation)
        if ($rows.Count -gt 0) {
            Show-Measurements $rows ($rows[0].Unit -eq 'ms')
        }
    }
    Write-Output 'Time: median/min/max. Query heap: maxima per hit group. MiB = 1048576 B.'
    Write-Output 'Heap excludes stack and process overhead. Zero heap does not mean zero stack storage.'
    Write-Output 'Total FM-index/locate measurements already include their component operations.'
    Write-Output "Raw measurements and configuration logs: $resultDir"
} finally {
    $env:Path = $originalPath
    Pop-Location
}
