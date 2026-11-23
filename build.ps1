# Builds the standalone //base with xmake and runs the test suite.
#
#   .\build.ps1                 configure + build + test
#   .\build.ps1 -Clean          wipe the build tree first
#   .\build.ps1 -Jobs 8         limit parallelism
#   .\build.ps1 -ClangDir C:\llvm\bin
#
# Requirements:
#   * xmake >= 2.9            (https://xmake.io)
#   * Visual Studio 2022      (MSVC 14.4x toolset + Windows SDK)
#   * clang-cl + lld         (Chromium's bundled LLVM or any LLVM >= 17)
#
# //base refuses to build with MSVC (see the assert in base/BUILD.gn); clang-cl
# is mandatory.  clang-cl is located via -ClangDir, $env:BASE_LLVM_DIR,
# .\tools\llvm\bin, the Chromium checkout used to extract the sources, or PATH.

#Requires -Version 5.1
param(
    [switch]$Clean,
    [int]$Jobs = 0,
    [string]$ClangDir
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $root

function Find-ClangDir {
    param([string]$Explicit)

    $candidates = @()
    if ($Explicit) { $candidates += $Explicit }
    if ($env:BASE_LLVM_DIR) { $candidates += $env:BASE_LLVM_DIR }
    $candidates += (Join-Path $root "tools\llvm\bin")
    $candidates += (Join-Path $root "..\chromium120.0.6099.299\src\third_party\llvm-build\Release+Asserts\bin")
    $candidates += "E:\src\chromium120.0.6099.299\src\third_party\llvm-build\Release+Asserts\bin"

    $onPath = Get-Command "clang-cl.exe" -ErrorAction SilentlyContinue
    if ($onPath) { $candidates += (Split-Path -Parent $onPath.Source) }

    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path (Join-Path $candidate "clang-cl.exe"))) {
            return (Resolve-Path $candidate).Path
        }
    }
    throw "clang-cl.exe not found. Pass -ClangDir <dir> or set BASE_LLVM_DIR."
}

$clangPath = Find-ClangDir -Explicit $ClangDir
Write-Host "using clang-cl from $clangPath" -ForegroundColor Cyan
$env:PATH = "$clangPath;$env:PATH"

if ($Jobs -le 0) { $Jobs = [Environment]::ProcessorCount }
$jobsArg = @("-j", "$Jobs")

if ($Clean) {
    Write-Host "cleaning build tree" -ForegroundColor Cyan
    & xmake clean -a -y | Out-Null
    if (Test-Path "build") { Remove-Item "build" -Recurse -Force }
}

Write-Host "configuring (release)" -ForegroundColor Cyan
# --runtimes=MD: the library, the tests and the xmake-repo packages all use the
# dynamic CRT.  The first configure also downloads and builds the packages
# (abseil, zlib, double-conversion, boringssl, gtest) if they are not cached.
& xmake f -m release --runtimes=MD --toolchain=clang-cl --base_compiler=clang-cl -y
if ($LASTEXITCODE -ne 0) { throw "xmake configure failed" }

Write-Host "building all targets ($Jobs jobs)" -ForegroundColor Cyan
& xmake build @jobsArg chromium_base base_tests base_smoke
if ($LASTEXITCODE -ne 0) { throw "build failed" }

$failed = 0

Write-Host ""
Write-Host "=== base_smoke (no googletest dependency) ===" -ForegroundColor Cyan
& ".\build\tests\base_smoke.exe"
if ($LASTEXITCODE -ne 0) { $failed++ }

Write-Host ""
Write-Host "=== base_tests (googletest) ===" -ForegroundColor Cyan
& ".\build\tests\base_tests.exe" --gtest_brief=1
if ($LASTEXITCODE -ne 0) { $failed++ }

Write-Host ""
if ($failed -ne 0) {
    Write-Host "$failed test binary/binaries failed" -ForegroundColor Red
    exit 1
}
Write-Host "all tests passed" -ForegroundColor Green
exit 0

