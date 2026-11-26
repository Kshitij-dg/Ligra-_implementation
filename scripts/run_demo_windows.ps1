[CmdletBinding()]
param([ValidateRange(1, 8)][int]$Threads = 4)

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $project 'build-win/ligraplus.exe'
$savedDynamic = $env:OMP_DYNAMIC

function Invoke-DemoCli {
    & $exe @args
    if ($LASTEXITCODE -ne 0) { throw "ligraplus $($args[0]) exited $LASTEXITCODE." }
}

Push-Location -LiteralPath $project
try {
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf) -or (Get-Item -LiteralPath $exe).Length -eq 0) {
        throw 'Build build-win/ligraplus.exe with scripts/build_windows.ps1 first.'
    }
    $env:OMP_DYNAMIC = 'FALSE'
    $out = New-Item -ItemType Directory -Force 'build-win/demo'
    $archive = Join-Path $out.FullName 'demo.lpg'
    $decoded = Join-Path $out.FullName 'decoded.txt'
    $csr = Join-Path $out.FullName 'csr.tsv'
    $compressed = Join-Path $out.FullName 'compressed.tsv'

    Write-Output '1. Encode and validate with two edges per chunk'
    Invoke-DemoCli encode data/demo.txt $archive 2
    Invoke-DemoCli validate data/demo.txt $archive
    Invoke-DemoCli decode $archive $decoded
    Get-Content -LiteralPath $decoded

    Write-Output '2. Compare complete BFS distances from original vertex ID 10'
    Invoke-DemoCli bfs csr data/demo.txt 10 $Threads $csr
    Invoke-DemoCli bfs compressed $archive 10 $Threads $compressed
    if ((Get-FileHash -LiteralPath $csr).Hash -ne (Get-FileHash -LiteralPath $compressed).Hash) {
        throw 'CSR and compressed distances differ.'
    }
    Get-Content -LiteralPath $compressed
    Write-Output 'PASS: validated chunked archive and identical full BFS distance files.'
} catch {
    Write-Output ("FAIL: " + $_.Exception.Message)
    throw
} finally {
    $env:OMP_DYNAMIC = $savedDynamic
    Pop-Location
}
