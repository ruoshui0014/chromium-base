# Verifies that chromium-base can be consumed by *other* projects, end to end:
#
#   1. build the library, its tests and the smoke test
#   2. generate the self-contained SDK (tools/make_sdk.py)
#   3. build + run examples/xmake-consumer   (xmake source-level integration)
#   4. build + run examples/cmake-consumer   (installed SDK via find_package)
#
#   .\tools\verify_consumers.ps1
#   .\tools\verify_consumers.ps1 -SkipCMake
#
#Requirements: xmake, clang-cl, CMake >= 3.20 and Visual Studio 2022 (the CMake
# consumer uses the ClangCL toolset, because //base headers reject MSVC).

#Requires -Version 5.1
param(
    [int]$Jobs = 0,
    [switch]$SkipCMake
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

function Find-ClangDir {
    $candidates = @()
    if ($env:BASE_LLVM_DIR) { $candidates += $env:BASE_LLVM_DIR }
    $candidates += (Join-Path $root "tools\llvm\bin")
    $candidates += "E:\src\chromium120.0.6099.299\src\third_party\llvm-build\Release+Asserts\bin"
    $onPath = Get-Command "clang-cl.exe" -ErrorAction SilentlyContinue
    if ($onPath) { $candidates += (Split-Path -Parent $onPath.Source) }
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path (Join-Path $candidate "clang-cl.exe"))) {
            return (Resolve-Path $candidate).Path
        }
    }
    throw "clang-cl.exe not found. Set BASE_LLVM_DIR."
}

$clangPath = Find-ClangDir
$env:PATH = "$clangPath;$env:PATH"
Write-Host "using clang-cl from $clangPath" -ForegroundColor Cyan

if ($Jobs -le 0) { $Jobs = [Environment]::ProcessorCount }

# ---------------------------------------------------------------- 1. library
Write-Host "`n[1/4] building chromium_base + tests" -ForegroundColor Cyan
& xmake f -m release --runtimes=MD -y | Out-Null
if ($LASTEXITCODE -ne 0) { throw "xmake configure failed" }
& xmake build -j $Jobs chromium_base base_tests base_smoke | Out-Null
if ($LASTEXITCODE -ne 0) { throw "library build failed" }
& ".\build\tests\base_smoke.exe"
if ($LASTEXITCODE -ne 0) { throw "base_smoke failed" }
& ".\build\tests\base_tests.exe" --gtest_brief=1
if ($LASTEXITCODE -ne 0) { throw "base_tests failed" }

# -------------------------------------------------------------------- 2. SDK
Write-Host "`n[2/4] generating SDK (sdk/)" -ForegroundColor Cyan
& python tools/make_sdk.py
if ($LASTEXITCODE -ne 0) { throw "SDK generation failed" }

# --------------------------------------------------------- 3. xmake consumer
Write-Host "`n[3/4] xmake consumer (examples/xmake-consumer)" -ForegroundColor Cyan
Push-Location examples/xmake-consumer
try {
    # -P . : the example lives inside this repository, which is itself an xmake
    # project; force the example's own project file.
    & xmake f -P . -m release --runtimes=MD -y | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "consumer configure failed" }
    & xmake build -P . -j $Jobs | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "consumer build failed" }
    & ".\build\windows\x64\release\consumer.exe"
    if ($LASTEXITCODE -ne 0) { throw "xmake consumer failed" }
} finally {
    Pop-Location
}

# --------------------------------------------------------- 4. cmake consumer
if (-not $SkipCMake) {
    Write-Host "`n[4/4] CMake consumer (examples/cmake-consumer, ClangCL)" -ForegroundColor Cyan
    $sdk = (Resolve-Path "sdk").Path
    $buildDir = "examples\cmake-consumer\build"
    Remove-Item $buildDir -Recurse -Force -ErrorAction SilentlyContinue
    & cmake -S examples/cmake-consumer -B $buildDir -G "Visual Studio 17 2022" -A x64 -T ClangCL "-DCMAKE_PREFIX_PATH=$sdk" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "cmake configure failed" }
    & cmake --build $buildDir --config Release | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "cmake build failed" }
    & ".\$buildDir\Release\consumer.exe"
    if ($LASTEXITCODE -ne 0) { throw "cmake consumer failed" }
}

Write-Host "`nall consumers built and passed" -ForegroundColor Green
exit 0
