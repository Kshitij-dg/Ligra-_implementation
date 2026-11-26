[CmdletBinding()]
param([string]$Compiler = 'g++', [switch]$Verify)

$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent $PSScriptRoot
$gxx = (Get-Command $Compiler -CommandType Application).Source
$savedPath = $env:Path
$savedDynamic = $env:OMP_DYNAMIC
Push-Location -LiteralPath $project
try {
    $env:Path = (Split-Path -Parent $gxx) + [IO.Path]::PathSeparator + $savedPath
    $target = & $gxx -dumpmachine
    if ($LASTEXITCODE -ne 0 -or $target -ne 'x86_64-w64-mingw32') {
        throw "Expected the existing x64 MinGW GCC toolchain, got '$target'."
    }
    $out = New-Item -ItemType Directory -Force build-win
    $staging = New-Item -ItemType Directory (Join-Path $out.FullName ("compile-" + [guid]::NewGuid()))
    $flags = @('-std=c++17', '-O2', '-fopenmp', '-Wall', '-Wextra', '-Wpedantic', '-Iinclude')
    $units = @('src/graph.cpp', 'src/codec.cpp', 'src/bfs.cpp', 'src/benchmark.cpp',
        'src/main.cpp', 'tests/test_codec.cpp', 'tests/test_bfs.cpp')
    Write-Output ("Compiler: " + ((& $gxx --version)[0]))
    Write-Output ("Flags: " + ($flags -join ' ') + ' / link: -static -fopenmp')
    foreach ($unit in $units) {
        $obj = Join-Path $staging.FullName ([IO.Path]::GetFileNameWithoutExtension($unit) + '.o')
        & $gxx @flags -c $unit -o $obj
        if ($LASTEXITCODE -ne 0) { throw "GCC failed compiling $unit (exit $LASTEXITCODE)." }
    }
    $targets = [ordered]@{
        ligraplus = @('graph', 'codec', 'bfs', 'benchmark', 'main')
        test_codec = @('graph', 'codec', 'test_codec')
        test_bfs = @('graph', 'codec', 'bfs', 'test_bfs')
    }
    foreach ($name in $targets.Keys) {
        $objects = $targets[$name] | ForEach-Object { Join-Path $staging.FullName "$_.o" }
        $exe = Join-Path $staging.FullName "$name.exe"
        & $gxx -static -fopenmp @objects -o $exe
        if ($LASTEXITCODE -ne 0 -or (Get-Item -LiteralPath $exe).Length -eq 0) {
            throw "GCC failed linking $name (exit $LASTEXITCODE)."
        }
    }
    $env:Path = $savedPath
    & (Join-Path $staging.FullName 'ligraplus.exe') --help
    if ($LASTEXITCODE -ne 0) { throw 'The staged CLI failed its native Windows smoke test.' }
    if ($Verify) {
        $env:OMP_DYNAMIC = 'FALSE'
        & (Join-Path $staging.FullName 'test_codec.exe')
        if ($LASTEXITCODE -ne 0) { throw 'Codec/chunk tests failed.' }
        & (Join-Path $staging.FullName 'test_bfs.exe') 8
        if ($LASTEXITCODE -ne 0) { throw 'BFS tests failed.' }
    }
    foreach ($name in $targets.Keys) {
        $exe = Join-Path $staging.FullName "$name.exe"
        $dest = Join-Path $out.FullName "$name.exe"
        Move-Item -LiteralPath $exe -Destination $dest -Force
        Write-Output ("Built build-win/{0}.exe ({1} bytes)" -f $name, (Get-Item -LiteralPath $dest).Length)
    }
} finally {
    $env:Path = $savedPath
    $env:OMP_DYNAMIC = $savedDynamic
    if ($staging -and (Test-Path -LiteralPath $staging.FullName)) {
        foreach ($unit in $units) {
            $obj = Join-Path $staging.FullName ([IO.Path]::GetFileNameWithoutExtension($unit) + '.o')
            if (Test-Path -LiteralPath $obj) { Remove-Item -LiteralPath $obj }
        }
        foreach ($name in $targets.Keys) {
            $exe = Join-Path $staging.FullName "$name.exe"
            if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe }
        }
        if (-not (Get-ChildItem -LiteralPath $staging.FullName -Force)) {
            Remove-Item -LiteralPath $staging.FullName
        }
    }
    Pop-Location
}
