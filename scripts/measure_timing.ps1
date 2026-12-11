# Runs `fm_index_cli --timing` repeatedly for each thread count and prints the
# median time of every build phase. The first run of each thread count is a
# warm-up (file cache, CPU clock) and is discarded.
#
# Example:
#   .\scripts\measure_timing.ps1 -Exe build\omp-release\fm_index_cli.exe `
#       -File "testing files\test-100MB\test-100MB.txt" -Threads 1,2,4,6,12 -Runs 5
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$File,
    # Comma-separated list. A string, because `powershell -File` passes 1,2,4
    # as one string, which [int[]] would parse as the single number 124.
    [string]$Threads = '1',
    [int]$Runs = 5,
    # Optional pattern: also time backward search and locate for it.
    [string]$Pattern = ''
)

$ErrorActionPreference = 'Stop'
$threadCounts = @($Threads -split ',' | ForEach-Object { [int]$_.Trim() })
foreach ($t in $threadCounts) {
    if ($t -lt 1 -or $t -gt 256) { throw "Invalid thread count: $t" }
}
$culture = [System.Globalization.CultureInfo]::InvariantCulture
$phases = @('Ucitavanje', 'Sufiksni niz', 'BWT', 'C tabela', 'Rank (Occ)', 'Ukupno izgradnja')
if ($Pattern -ne '') { $phases += @('Backward search', 'Locate') }

function Get-Median([double[]]$values) {
    $sorted = @($values | Sort-Object)
    $middle = [int][Math]::Floor($sorted.Count / 2)
    if ($sorted.Count % 2 -eq 1) { return $sorted[$middle] }
    return ($sorted[$middle - 1] + $sorted[$middle]) / 2
}

$previous = $env:OMP_NUM_THREADS
$results = @()
try {
    foreach ($t in $threadCounts) {
        $env:OMP_NUM_THREADS = "$t"
        $samples = @{}
        foreach ($phase in $phases) { $samples[$phase] = New-Object System.Collections.Generic.List[double] }
        $actual = $null
        for ($run = 0; $run -le $Runs; $run++) {
            if ($Pattern -ne '') { $output = & $Exe --timing $File $Pattern } else { $output = & $Exe --timing $File }
            if ($LASTEXITCODE -ne 0) { throw "fm_index_cli failed (exit $LASTEXITCODE)" }
            if ($run -eq 0) { continue }  # warm-up
            foreach ($line in $output) {
                if ($line -match '^Niti \(OpenMP\): (\d+)') { $actual = [int]$Matches[1] }
                foreach ($phase in $phases) {
                    if ($line -match ('^' + [regex]::Escape($phase) + ':\s+([0-9.]+) s')) {
                        $samples[$phase].Add([double]::Parse($Matches[1], $culture))
                    }
                }
            }
        }
        $row = [ordered]@{ 'Niti' = $actual }
        foreach ($phase in $phases) { $row[$phase] = Get-Median $samples[$phase].ToArray() }
        $results += [pscustomobject]$row
        Write-Host ("Niti {0}: ukupno izgradnja (medijan od {1}) = {2:N3} s" -f $actual, $Runs, $row['Ukupno izgradnja'])
    }
} finally {
    $env:OMP_NUM_THREADS = $previous
}

$results | Format-Table -AutoSize
