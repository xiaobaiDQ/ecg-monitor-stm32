param(
    [string]$Gcc = "E:\DevTools\mingw64\bin\gcc.exe"
)

# Host-side firmware unit tests: build firmware/services pure C modules and run tests/firmware.
# Usage: powershell -ExecutionPolicy Bypass -File .\tests\firmware\run.ps1
$ErrorActionPreference = "Stop"

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent (Split-Path -Parent $here)
$build = Join-Path $here "build"
$exe = Join-Path $build "firmware_tests.exe"

if (-not (Test-Path $Gcc)) {
    Write-Error "Host compiler not found: $Gcc"
    exit 2
}

New-Item -ItemType Directory -Force -Path $build | Out-Null

$sources = @()
$sources += (Get-ChildItem -Path $here -Filter *.c | Select-Object -ExpandProperty FullName)
$sources += (Get-ChildItem -Path (Join-Path $root "firmware\services") -Filter *.c | Select-Object -ExpandProperty FullName)

$compileArgs = @(
    "-std=c99",
    "-Wall",
    "-Wextra",
    "-Werror",
    "-O2",
    "-I", (Join-Path $root "firmware\services"),
    "-I", (Join-Path $root "firmware\config"),
    "-o", $exe
) + $sources

& $Gcc @compileArgs
if ($LASTEXITCODE -ne 0) {
    Write-Error "Build failed (exit code $LASTEXITCODE)"
    exit $LASTEXITCODE
}

& $exe
exit $LASTEXITCODE