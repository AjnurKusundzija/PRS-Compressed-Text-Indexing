param([ValidateSet('500MB','1GB','both')][string]$Size='both')
$ErrorActionPreference='Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$dir=New-Item -ItemType Directory -Force "$root/build/v3/files"
foreach($item in @('500MB','1GB')){
 if($Size -ne 'both' -and $Size -ne $item){continue}
 $entryName="test-$item.txt"
 $bytes=if($item -eq '500MB'){500000000}else{1000000000}
 $file=Join-Path $dir.FullName $entryName
 $zip=[IO.Compression.ZipFile]::OpenRead("$root/testing files/test-$item.zip")
 try {
  $entry=$zip.GetEntry($entryName)
  if(!$entry -or $entry.Length -ne $bytes){throw "Unexpected entry $entryName"}
  $timer=[Diagnostics.Stopwatch]::StartNew()
  [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$file,$true)
  $timer.Stop()
  if((Get-Item -LiteralPath $file).Length -ne $bytes){throw "Wrong length $file"}
  $sha=(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash
  "$entryName,$bytes,$sha,$($timer.ElapsedMilliseconds)" | Set-Content "$file.csv" -Encoding ascii
  Get-Content "$file.csv"
 } finally {$zip.Dispose()}
}
