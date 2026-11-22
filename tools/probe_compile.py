#!/usr/bin/env python3
"""Compile every //base translation unit in parallel and report *all* errors.

xmake/ninja stops at the first failing translation unit, which makes fixing a
fresh extraction slow.  This probe uses the exact same command line as
xmake.lua and keeps going after failures, so one run yields the complete error
inventory.

Usage:
    python tools/probe_compile.py [-j 16]
"""

from __future__ import annotations

import argparse
import concurrent.futures
import collections
import os
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
DEFAULT_LLVM = Path(
    os.environ.get(
        "BASE_LLVM_DIR",
        r"E:\src\chromium120.0.6099.299\src\third_party\llvm-build\Release+Asserts\bin",
    )
)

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

INCLUDES = [
    "-I.", "-Igen", "-Ibuild_config", r"-Ibase\allocator\partition_allocator\src",
    r"-Igen\base\allocator\partition_allocator\src", r"-Ithird_party\abseil-cpp",
    r"-Ithird_party\boringssl\src\include",
    r"-Ithird_party\googletest\src\googletest\include",
    r"-Ithird_party\googletest\src\googlemock\include",
]

FLAGS = [
    "-c", "--target=x86_64-pc-windows-msvc", "-MT", "-O2", "-std:c++20",
    "/GR-", "/utf-8", "/bigobj", "/Zc:twoPhase", "/Zc:sizedDealloc-", "/Oy-",
    "/Gy", "/Gw", "-fmsc-version=1934", "-fno-delete-null-pointer-checks",
    "-fno-strict-overflow", "-fmerge-all-constants", "-Wno-unused-parameter",
    "-Wno-missing-field-initializers", "-Wno-invalid-offsetof",
    "-Wno-nullability-completeness", "-Wno-enum-compare-conditional",
    "-Wno-trigraphs",
]

EXTRA_SOURCES = [
    "base/json/json_reader.cc",
    "third_party/boringssl/src/shim/crypto_shim.cc",
    "third_party/zlib/crc32.cc",
]


def compile_one(clang: Path, obj_dir: Path, src: str) -> tuple[str, bool, str]:
    obj = obj_dir / (src.replace("/", "_").replace("\\", "_") + ".obj")
    # xmake passes native (backslash) paths, and base/location.cc's
    # static_assert on __FILE__ depends on that, so mirror it here.
    native_src = src.replace("/", "\\")
    cmd = [str(clang), *FLAGS, *[f"-D{d}" for d in DEFINES], *INCLUDES,
           f"/Fo{obj}", native_src]
    proc = subprocess.run(cmd, cwd=REPO, capture_output=True, text=True,
                          errors="replace")
    return src, proc.returncode == 0, proc.stdout + proc.stderr


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 8)
    ap.add_argument("--llvm", default=str(DEFAULT_LLVM))
    args = ap.parse_args()

    clang = Path(args.llvm) / "clang-cl.exe"
    if not clang.is_file():
        raise SystemExit(f"clang-cl.exe not found: {clang}")

    manifest = REPO / "tools" / "base_sources_win_x64_release.txt"
    sources = [line.strip() for line in manifest.read_text(encoding="utf-8").splitlines()
               if line.strip() and not line.startswith("#")]
    sources += EXTRA_SOURCES

    obj_dir = REPO / "_probe"
    obj_dir.mkdir(exist_ok=True)

    print(f"probing {len(sources)} translation units with {args.jobs} jobs ...")
    failures: list[tuple[str, str]] = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = [pool.submit(compile_one, clang, obj_dir, s) for s in sources]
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
            if "error:" not in line:
                continue
            msg = line.split("error:", 1)[1].strip()
            messages[msg] += 1
            first_seen.setdefault(msg, f"{src}: {line.split('error:')[0].strip()}")
    for msg, count in messages.most_common(80):
        print(f"{count:4d}  {msg}")
        print(f"        first: {first_seen[msg]}")
    return 1


if __name__ == "__main__":
    raise SystemExit(main())

