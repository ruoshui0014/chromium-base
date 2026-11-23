# Builds chromium_base with every supported compiler and reports the result.
#
#   .\tools\verify_toolchains.ps1
#   .\tools\verify_toolchains.ps1 -Compilers clang-cl,msvc
#
# Supported: clang-cl (MSVC ABI), msvc/cl.exe (MSVC ABI), MinGW gcc and MinGW
# clang (GNU ABI).  Each compiler gets its own build directory (build\<name>).
#
# Notes
#   * //base needs C++20 and the dynamic CRT (/MD) for the xmake-repo packages.
#   * The GNU ABI builds use compat/ (CNG crypto shim, WRL/ATL shims) and skip
#     the three WinRT-only translation units (mingw-w64 has no usable WinRT
#     headers); see README.

#Requires -Version 5.1
param(
    [string[]]$Compilers = @("clang-cl", "msvc", "mingw"),
    [string]$GccDir = "D:\mingw64\bin",
    [int]$Jobs = 0
)

$ErrorActionPreference = "Continue"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

function Find-ClangDir {
    $candidates = @()
    if ($env:BASE_LLVM_DIR) { $candidates += $env:BASE_LLVM_DIR }
    $candidates += (Join-Path $root "tools\llvm\bin")
    $candidates += "E:\src\chromium120.0.6099.299\src\third_party\llvm-build\Release+Asserts\bin"
    $candidates += "D:\Program Files\LLVM\bin"
    $onPath = Get-Command "clang-cl.exe" -ErrorAction SilentlyContinue
    if ($onPath) { $candidates += (Split-Path -Parent $onPath.Source) }
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path (Join-Path $candidate "clang-cl.exe"))) {
            return (Resolve-Path $candidate).Path
        }
    }
    return $null
}

if ($Jobs -le 0) { $Jobs = [Environment]::ProcessorCount }

$clangPath = Find-ClangDir
$results = @()

foreach ($compiler in $Compilers) {
    Write-Host "`n=== $compiler ===" -ForegroundColor Cyan
    $buildDir = Join-Path $root "build\$compiler"
    $env:PATH = ($env:PATH -split ';' | Where-Object {
        $_ -and $_ -notmatch '\\mingw64\\bin$' -and $_ -notmatch 'llvm-build\\Release\+Asserts\\bin$' -and $_ -ne $clangPath
    }) -join ';'

    switch ($compiler) {
        "clang-cl" {
            if (-not $clangPath) { throw "clang-cl not found" }
            $env:PATH = "$clangPath;$env:PATH"
            $toolchain = "clang-cl"
            $baseCompiler = "clang-cl"
        }
        "msvc" {
            $toolchain = "msvc"
            $baseCompiler = "msvc"
        }
        "mingw" {
            if (-not (Test-Path (Join-Path $GccDir "g++.exe"))) {
                throw "MinGW g++ not found in $GccDir (set -GccDir)"
            }
            $env:PATH = "$GccDir;$env:PATH"
            $toolchain = "mingw"
            $baseCompiler = "mingw"
            $platform = "mingw"
        }
        "mingw-clang" {
            if (-not $clangPath) { throw "clang not found" }
            $env:PATH = "$GccDir;$clangPath;$env:PATH"
            $toolchain = "mingw"
            $baseCompiler = "mingw"
            $platform = "mingw"
        }
        default { throw "unknown compiler: $compiler" }
    }

    $platArgs = @()
    if ($platform) { $platArgs = @("-p", $platform) }

    Remove-Item $buildDir -Recurse -Force -ErrorAction SilentlyContinue
    & xmake f -c -o $buildDir @platArgs -m release --toolchain=$toolchain --base_compiler=$baseCompiler -y 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        Write-Host "configure FAILED" -ForegroundColor Red
        $results += [pscustomobject]@{ Compiler = $compiler; Configure = "FAILED"; Build = "-" }
        continue
    }
    & xmake build -j $Jobs chromium_base 2>&1 | Out-Null
    $buildOk = ($LASTEXITCODE -eq 0)
    $lib = Get-ChildItem $buildDir -Recurse -Filter "chromium_base.lib" -ErrorAction SilentlyContinue |
           Select-Object -First 1
    if ($buildOk -and $lib) {
        Write-Host ("build ok: {0:N1} MB" -f ($lib.Length / 1MB)) -ForegroundColor Green
        $results += [pscustomobject]@{ Compiler = $compiler; Configure = "ok"; Build = "ok" }
    } else {
        Write-Host "build FAILED" -ForegroundColor Red
        $results += [pscustomobject]@{ Compiler = $compiler; Configure = "ok"; Build = "FAILED" }
    }
}

Write-Host "`n=== summary ===" -ForegroundColor Cyan
$results | Format-Table -AutoSize
$failed = @($results | Where-Object { $_.Build -ne "ok" })
if ($failed.Count -gt 0) { exit 1 }
Write-Host "all toolchains built chromium_base" -ForegroundColor Green
exit 0
