param(
    [switch]$Run,
    [switch]$Demo
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $ProjectRoot

if (-not (Test-Path "build")) {
    New-Item -ItemType Directory -Path "build" | Out-Null
}

$Sources = @(
    "src/main.cpp",
    "src/world.cpp",
    "src/rules.cpp",
    "src/engine.cpp",
    "src/ui.cpp"
)

$OutputExe = "build/gridbot.exe"

Write-Host "[GridBot] Compiling C++17 modular project..." -ForegroundColor Cyan
& g++ -std=c++17 -O2 -Wall -Wextra -pedantic -Iinclude @Sources -o $OutputExe
if ($LASTEXITCODE -ne 0) {
    throw "Compilation failed with exit code $LASTEXITCODE"
}
Write-Host "[GridBot] Build succeeded -> $OutputExe" -ForegroundColor Green

if ($Demo) {
    & ".\$OutputExe" --demo
} elseif ($Run) {
    & ".\$OutputExe"
}
