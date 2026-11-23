#!/usr/bin/env python3
"""Compile //base translation units with any of the supported compilers and
report *all* errors (xmake stops at the first failing TU, which makes porting
slow).

Supported families:
    clang-cl   Chromium's LLVM clang-cl (MSVC ABI)          [current default]
    msvc       Visual Studio cl.exe (MSVC ABI)
    gcc        MinGW-w64 g++ (GNU ABI)
    clang-gnu  LLVM clang++ targeting x86_64-w64-mingw32 (GNU ABI)

Usage:
    python tools/probe_compile.py -f msvc -j 16
    python tools/probe_compile.py -f gcc --limit 20
    python tools/probe_compile.py -f gcc base/strings/string_util.cc ...
"""

from __future__ import annotations

import argparse
import collections
import json
import concurrent.futures
import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent

# cl/gcc emit localized diagnostics; always print as UTF-8 so a GBK console
# cannot crash the summary.
if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")

DEFAULT_CLANG_DIR = Path(
    os.environ.get(
        "BASE_LLVM_DIR",
        r"E:\src\chromium120.0.6099.299\src\third_party\llvm-build\Release+Asserts\bin",
    )
)
VSWHERE = Path(r"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe")
MINGW_ROOT = Path(os.environ.get("BASE_MINGW_DIR", r"D:\mingw64"))

DEFINES = [
    "USE_AURA=1", "OFFICIAL_BUILD", "NDEBUG", "NVALGRIND",
    "DYNAMIC_ANNOTATIONS_ENABLED=0", "IS_RAW_PTR_IMPL", "_ATL_NO_OPENGL",
    "_CRT_NONSTDC_NO_WARNINGS", "_CRT_RAND_S", "_CRT_SECURE_NO_DEPRECATE",
    "_HAS_NODISCARD", "_SCL_SECURE_NO_DEPRECATE", "_SECURE_ATL", "_UNICODE",
    "_WINDOWS", "_WINSOCK_DEPRECATED_NO_WARNINGS", "_WIN32_WINNT=0x0A00",
    "CERT_CHAIN_PARA_HAS_EXTRA_FIELDS", "NOMINMAX",
    "NTDDI_VERSION=NTDDI_WIN11_GE", "PSAPI_VERSION=2", "UNICODE", "WIN32",
    "WIN32_LEAN_AND_MEAN", "WINAPI_FAMILY=WINAPI_FAMILY_DESKTOP_APP",
    "WINVER=0x0A00", "__STD_C", "__WRL_ENABLE_FUNCTION_STATICS__",
    "UNSAFE_BUFFERS_BUILD",
]

INCLUDE_DIRS = [
    ".", "gen", "build_config",
    r"base\allocator\partition_allocator\src",
    r"gen\base\allocator\partition_allocator\src",
]


def package_include_dirs() -> list[str]:
    """The xmake-repo package include dirs used by the real build."""
    for cc in (REPO / ".vscode" / "compile_commands.json",
               REPO / "build" / "compile_commands.json"):
        if not cc.is_file():
            continue
        try:
            entries = json.loads(cc.read_text(encoding="utf-8-sig"))
        except (OSError, ValueError):
            continue
        dirs: list[str] = []
        for entry in entries:
            for arg in entry.get("arguments", []):
                if arg.startswith("-I") and ".xmake" in arg and "packages" in arg:
                    path = arg[2:]
                    if path not in dirs:
                        dirs.append(path)
        if dirs:
            return dirs
    return []

EXTRA_SOURCES = [
    "base/json/json_reader.cc",
    "third_party/modp_b64/modp_b64.cc",
    "base/third_party/superfasthash/superfasthash.c",
    "shims/trace_event_disabled.cc",
    "shims/partition_alloc_disabled.cc",
]


def find_vs_install() -> Path:
    out = subprocess.run([str(VSWHERE), "-latest", "-products", "*",
                          "-property", "installationPath"],
                         capture_output=True, text=True)
    path = out.stdout.strip()
    if not path:
        raise SystemExit("Visual Studio not found via vswhere")
    return Path(path)


def msvc_env() -> dict[str, str]:
    install = find_vs_install()
    vcvars = install / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
    if not vcvars.is_file():
        raise SystemExit(f"vcvars64.bat not found: {vcvars}")
    # shell=True: cmd needs the whole "call ... && set" line as one string,
    # otherwise the quoted batch path is mangled.
    out = subprocess.run(f'call "{vcvars}" >nul 2>&1 && set', shell=True,
                         capture_output=True, text=True, errors="replace")
    env = dict(os.environ)
    for line in out.stdout.splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            # cmd prints "Path=" while Python/dict lookups are case sensitive.
            env[key.upper()] = value
    return env


def make_command(family: str, env: dict[str, str], obj: Path,
                 src: str) -> tuple[list[str], dict[str, str]]:
    """Returns (argv, env)."""
    src_native = src.replace("/", "\\")

    if family in ("clang-cl", "msvc"):
        defines = [f"-D{d}" if family == "clang-cl" else f"/D{d}" for d in DEFINES]
        includes = [f"-I{inc}" if family == "clang-cl" else f"/I{inc}"
                    for inc in INCLUDE_DIRS]
        includes += [f"-I{d}" if family == "clang-cl" else f"/I{d}"
                     for d in package_include_dirs()]
        common = ["/c", "/nologo", "/std:c++20", "/EHsc", "/GR-", "/MD",
                  "/utf-8", "/bigobj", "/O2", "/Zc:twoPhase",
                  "/Zc:sizedDealloc-", "/Z7"]
        if family == "clang-cl":
            clang = DEFAULT_CLANG_DIR / "clang-cl.exe"
            args = [str(clang), "--target=x86_64-pc-windows-msvc", *common,
                    *defines, *includes, f"/Fo{obj}", src_native]
            return args, env
        cl_path = shutil.which("cl.exe", path=env.get("PATH", ""))
        if not cl_path:
            raise SystemExit("cl.exe not found after vcvars")
        cl = Path(cl_path)
        # MSVC needs the conforming preprocessor for //base's __VA_OPT__ based
        # macros, and __cplusplus must report C++20 for PartitionAlloc's check.
        common = [c for c in common if c != "/Zc:twoPhase"]
        common += ["/Zc:preprocessor", "/Zc:__cplusplus"]
        args = [str(cl), *common, *defines, *includes,
                f"/Fo{obj}", src_native]
        return args, env

    # GNU family (mingw-w64)
    defines = [f"-D{d}" for d in DEFINES]
    includes = [f"-I{inc}" for inc in INCLUDE_DIRS]
    # MinGW lacks <wrl/implements.h> and ATL; compat/ provides the subset that
    # //base uses.
    includes.insert(0, "-Icompat")

    includes += [f"-I{d}" for d in package_include_dirs()]
    common = ["-c", "-std=c++20", "-O1", "-fno-rtti",
              "-fno-strict-overflow", "-fno-delete-null-pointer-checks",
              "-fms-extensions", "-w",
              "-fdebug-prefix-map=" + str(REPO) + "=.",
              "-o", str(obj)]
    if family == "gcc":
        gxx = MINGW_ROOT / "bin" / "g++.exe"
        # GNU toolchains must see forward slashes: base/location.cc asserts on
        # the __FILE__ prefix format.
        args = [str(gxx), *common, *defines, *includes, src]
        return args, env
    clangxx = DEFAULT_CLANG_DIR.parent.parent.parent.parent / "bin" / "clang++.exe"
    if not clangxx.is_file():
        clangxx = Path(r"D:\Program Files\LLVM\bin\clang++.exe")
    args = [str(clangxx), "--target=x86_64-w64-windows-gnu",
            f"--gcc-toolchain={MINGW_ROOT}", *common, "-stdlib=libstdc++",
            *defines, *includes, src]
    return args, env


def compile_one(family: str, env: dict[str, str], obj_dir: Path,
                src: str) -> tuple[str, bool, str]:
    obj = obj_dir / (src.replace("/", "_").replace("\\", "_") + ".obj")
    argv, cmd_env = make_command(family, env, obj, src)
    proc = subprocess.run(argv, cwd=REPO, capture_output=True, text=True,
                          errors="replace", env=cmd_env)
    return src, proc.returncode == 0, proc.stdout + proc.stderr


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("-f", "--family", default="clang-cl",
                    choices=["clang-cl", "msvc", "gcc", "clang-gnu"])
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 8)
    ap.add_argument("--limit", type=int, default=0,
                    help="only probe the first N translation units")
    ap.add_argument("--manifest", default="tools/base_sources_win_x64_release.txt")
    ap.add_argument("sources", nargs="*")
    args = ap.parse_args()

    if args.sources:
        sources = args.sources
    else:
        manifest = REPO / args.manifest
        sources = [line.strip() for line in
                   manifest.read_text(encoding="utf-8").splitlines()
                   if line.strip() and not line.startswith("#")]
        sources += EXTRA_SOURCES
    if args.limit:
        sources = sources[:args.limit]

    env = msvc_env() if args.family == "msvc" else dict(os.environ)
    obj_dir = REPO / "_probe" / args.family
    obj_dir.mkdir(parents=True, exist_ok=True)

    print(f"probing {len(sources)} TU(s) with {args.family}, {args.jobs} jobs ...")
    failures: list[tuple[str, str]] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = [pool.submit(compile_one, args.family, env, obj_dir, s)
                   for s in sources]
        for fut in concurrent.futures.as_completed(futures):
            src, ok, output = fut.result()
            if not ok:
                (obj_dir / (src.replace("/", "_") + ".log")).write_text(
                    output, encoding="utf-8")
                failures.append((src, output))

    print(f"\npassed: {len(sources) - len(failures)} / {len(sources)}, "
          f"failed: {len(failures)}")
    if not failures:
        return 0

    print("\n=== failing files ===")
    for src, _ in sorted(failures):
        print(f"  {src}")

    print("\n=== unique error messages ===")
    messages = collections.Counter()
    first_seen = {}
    for src, output in failures:
        for line in output.splitlines():
            lower = line.lower()
            if "error" not in lower:
                continue
            msg = line.split("error", 1)[-1].lstrip(": ").strip()
            if not msg:
                continue
            messages[msg] += 1
            first_seen.setdefault(msg, src)
    for msg, count in messages.most_common(60):
        print(f"{count:4d}  {msg}")
        print(f"        first: {first_seen[msg]}")
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
