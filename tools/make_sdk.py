#!/usr/bin/env python3
"""Build an installable SDK from the built chromium_base library.

Produces a self-contained tree that CMake and other build systems can consume
directly (no xmake, no network):

    sdk/
      include/                     merged public headers:
                                     base/**            //base headers
                                     build/**           build_config/build_config.h
                                                        + generated *_buildflags.h
                                     partition_alloc/** raw_ptr headers
                                     absl/**, openssl/**,
                                     double-conversion/**, gtest/**,
                                     zlib.h             xmake-repo dependency headers
      lib/                         chromium_base.lib + the xmake-repo dependency
                                   static libraries (absl_*.lib, crypto.lib, ...)
      lib/cmake/chromium-base/     chromium-base-config.cmake (find_package)
      lib/pkgconfig/               chromium-base.pc
      SDK-README.md                how to consume it

The xmake-repo package locations are provided by the xmake task
`xmake chromium-base-sdk`, which writes a `<name>=<installdir>` manifest; when
the manifest is not given the package directories are looked up in the xmake
package cache by name and version.

Usage:
    python tools/make_sdk.py                     # uses build/sdk-packages.txt if present
    python tools/make_sdk.py --out sdk
    xmake chromium-base-sdk                      # recommended (resolves packages via xmake)
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
DEFAULT_OUT = REPO / "sdk"

# Package name -> (version, expected header that proves the installdir is right)
PACKAGES = {
    "abseil": ("20230802.1", "absl/base/config.h"),
    "zlib": ("v1.3.1", "zlib.h"),
    "double-conversion": ("v3.3.0", "double-conversion/double-conversion.h"),
    "boringssl": ("2025.11.24", "openssl/base.h"),
    "gtest": ("v1.14.0", "gtest/gtest_prod.h"),
}

SYSTEM_LIBS = [
    "advapi32", "bcrypt", "cfgmgr32", "comdlg32", "crypt32", "dbghelp",
    "delayimp", "gdi32", "imm32", "kernel32", "mpr", "netapi32", "ntdll",
    "ole32", "oleacc", "oleaut32", "onecore", "pdh", "powrprof", "propsys",
    "psapi", "secur32", "setupapi", "shcore", "shell32", "shlwapi", "user32",
    "userenv", "uuid", "version", "wbemuuid", "windowsapp", "winmm",
    "winspool", "ws2_32", "wtsapi32",
]

PUBLIC_DEFINES = [
    "NDEBUG", "OFFICIAL_BUILD", "DYNAMIC_ANNOTATIONS_ENABLED=0",
    "IS_RAW_PTR_IMPL", "_WIN32_WINNT=0x0A00", "NTDDI_VERSION=NTDDI_WIN11_GE",
    "NOMINMAX", "UNICODE", "WIN32_LEAN_AND_MEAN", "WINVER=0x0A00", "_UNICODE",
]

PUBLIC_OPTIONS = ["/GR-", "/Zc:sizedDealloc-", "/Zc:twoPhase", "/bigobj", "/utf-8"]

# cl.exe (the usual CMake consumer on Windows) knows all of PUBLIC_OPTIONS
# except /Zc:twoPhase, which is clang-cl specific.
CMAKE_OPTIONS = [o for o in PUBLIC_OPTIONS if o != "/Zc:twoPhase"]

# <...>\.xmake\packages\<letter>\<name>\<version>\<hash>\include
PACKAGE_INCLUDE = re.compile(
    r"[\\/]packages[\\/][a-z][\\/]([^\\/]+)[\\/][^\\/]+[\\/][0-9a-f]{32}[\\/]include$",
    re.IGNORECASE,
)


def copy_tree(src: Path, dst: Path, pattern: str | tuple[str, ...] = "*") -> int:
    patterns = (pattern,) if isinstance(pattern, str) else pattern
    count = 0
    for path in (p for pattern in patterns for p in src.rglob(pattern)):
        if not path.is_file():
            continue
        rel = path.relative_to(src)
        target = dst / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, target)
        count += 1
    return count


def find_library() -> Path:
    candidates = sorted(
        (REPO / "build").glob("**/chromium_base.lib"), key=lambda p: p.stat().st_mtime
    )
    if not candidates:
        raise SystemExit(
            "chromium_base.lib not found. Build it first:\n"
            "    .\\build.ps1            (or)  xmake build chromium_base"
        )
    return candidates[-1]


def resolve_packages(manifest: Path | None) -> dict[str, Path]:
    resolved: dict[str, Path] = {}

    if manifest and manifest.is_file():
        for line in manifest.read_text(encoding="utf-8").splitlines():
            line = line.strip()
            if not line or "=" not in line:
                continue
            name, directory = line.split("=", 1)
            path = Path(directory)
            if path.is_dir():
                resolved[name.strip()] = path

    # xmake records the exact include dirs it used in compile_commands.json;
    # that is the authoritative package configuration for this build (the
    # package cache can contain several hashes for the same version).
    if not resolved:
        for cc_path in (REPO / ".vscode" / "compile_commands.json",
                        REPO / "build" / "compile_commands.json"):
            if not cc_path.is_file():
                continue
            try:
                entries = json.loads(cc_path.read_text(encoding="utf-8-sig"))
            except (OSError, ValueError):
                continue
            for entry in entries:
                for arg in entry.get("arguments", []):
                    if not arg.startswith("-I"):
                        continue
                    include_dir = arg[2:].strip('"')
                    match = PACKAGE_INCLUDE.search(include_dir)
                    if match and Path(include_dir).is_dir():
                        resolved.setdefault(match.group(1), Path(include_dir).parent)
            if resolved:
                break

    root = Path(os.environ.get("USERPROFILE", Path.home())) / ".xmake" / "packages"
    for name, (version, probe) in PACKAGES.items():
        if name in resolved:
            continue
        # <cache>/<letter>/<name>/<version>/<hash>/
        letter = name[0].lower()
        for candidate in sorted((root / letter / name / version).glob("*")):
            if (candidate / "include" / probe).is_file():
                resolved[name] = candidate
                break
    missing = [n for n in PACKAGES if n not in resolved]
    if missing:
        raise SystemExit(
            "cannot locate xmake-repo package(s): " + ", ".join(missing) + "\n"
            "Run `.\\build.ps1` (or `xmake f -m release --runtimes=MD -y` + "
            "`xmake build chromium_base`) first."
        )
    return resolved


def write_cmake_config(out: Path, libs: list[str]) -> None:
    lib_dir = "${_CBS_PREFIX}/lib"
    quoted = "\n".join(f'    "{lib_dir}/{lib}"' for lib in libs)
    defines = ";".join(PUBLIC_DEFINES)
    options = ";".join(CMAKE_OPTIONS)
    syslibs = ";".join(SYSTEM_LIBS)
    (out / "lib" / "cmake" / "chromium-base").mkdir(parents=True, exist_ok=True)
    (out / "lib" / "cmake" / "chromium-base" / "chromium-base-config.cmake").write_text(
        f"""# Generated by tools/make_sdk.py -- Chromium //base (trimmed) SDK.
#
#   find_package(chromium-base CONFIG REQUIRED)
#   target_link_libraries(app PRIVATE chromium_base)
#
get_filename_component(_CBS_PREFIX "${{CMAKE_CURRENT_LIST_DIR}}/../../.." ABSOLUTE)

set(CHROMIUM_BASE_INCLUDE_DIR "${{_CBS_PREFIX}}/include")
set(CHROMIUM_BASE_LIBRARY "${{_CBS_PREFIX}}/lib/chromium_base.lib")
set(CHROMIUM_BASE_VERSION "120.0.6099.299")
set(CHROMIUM_BASE_FOUND TRUE)

if(NOT TARGET chromium_base)
    add_library(chromium_base STATIC IMPORTED)
    set_target_properties(chromium_base PROPERTIES
        IMPORTED_LOCATION "${{CHROMIUM_BASE_LIBRARY}}"
        INTERFACE_INCLUDE_DIRECTORIES "${{CHROMIUM_BASE_INCLUDE_DIR}}"
        INTERFACE_COMPILE_OPTIONS "{options}"
        INTERFACE_COMPILE_DEFINITIONS "{defines}")
    target_compile_features(chromium_base INTERFACE cxx_std_20)
    set(_CBS_DEPS
{quoted}
    )
    target_link_libraries(chromium_base INTERFACE
        ${{_CBS_DEPS}}
        {syslibs}
    )
endif()
""",
        encoding="utf-8",
    )


def write_pkg_config(out: Path, libs: list[str]) -> None:
    (out / "lib" / "pkgconfig").mkdir(parents=True, exist_ok=True)
    lib_flags = " ".join(f"-l{lib[:-4]}" for lib in libs)
    (out / "lib" / "pkgconfig" / "chromium-base.pc").write_text(
        f"""prefix=${{pcfiledir}}/../..
includedir=${{prefix}}/include
libdir=${{prefix}}/lib

Name: chromium-base
Description: Chromium //base (trimmed standalone build, xmake)
Version: 120.0.6099.299
Cflags: -I${{includedir}} -std=c++20 {" ".join("-D" + d for d in PUBLIC_DEFINES)}
Libs: -L${{libdir}} -lchromium_base {lib_flags}
Libs.private: {" ".join("-l" + s for s in SYSTEM_LIBS)}
""",
        encoding="utf-8",
    )


def write_readme(out: Path) -> None:
    (out / "SDK-README.md").write_text(
        """# chromium-base SDK

Self-contained build of Chromium 120's `//base` (trimmed) produced by
`tools/make_sdk.py`.

## CMake

```cmake
find_package(chromium-base CONFIG REQUIRED)   # add <sdk>/lib/cmake to CMAKE_PREFIX_PATH
target_link_libraries(app PRIVATE chromium_base)
```

Requirements of the imported target are propagated: include dirs, C++20,
`NDEBUG`/`OFFICIAL_BUILD`, `/GR-`, `/utf-8`, the dependency static libraries and
the Windows system libraries.

## pkg-config

```sh
pkg-config --cflags --libs chromium-base     # PKG_CONFIG_PATH=<sdk>/lib/pkgconfig
```

## Notes

* //base requires clang-cl on Windows (its headers `#error` out on MSVC).  With
  the Visual Studio generator configure with `-T ClangCL`, or point
  `CMAKE_CXX_COMPILER` at clang-cl.
* Compiled with clang-cl against the dynamic CRT (`/MD`); the consumer must use
  `/MD` too (CMake's default `Release` configuration does).
* The static libraries of abseil / BoringSSL / zlib / double-conversion are
  bundled under `lib/`, and their headers under `include/`.
* Built without tracing and PartitionAlloc (see the project README); `raw_ptr`
  is a no-op and `TRACE_EVENT` macros compile to nothing.
""",
        encoding="utf-8",
    )


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(DEFAULT_OUT))
    ap.add_argument("--packages", default=str(REPO / "build" / "sdk-packages.txt"))
    args = ap.parse_args()

    out = Path(args.out).resolve()
    manifest = Path(args.packages) if args.packages else None
    packages = resolve_packages(manifest)
    library = find_library()

    if out.exists():
        shutil.rmtree(out)
    include = out / "include"
    lib = out / "lib"
    include.mkdir(parents=True)
    lib.mkdir(parents=True)

    # --- //base headers -----------------------------------------------------
    count = copy_tree(REPO / "base", include / "base", ("*.h", "*.inc"))
    # generated buildflag headers: gen/base -> base/, gen/build -> build/
    count += copy_tree(REPO / "gen" / "base", include / "base", "*.h")
    count += copy_tree(REPO / "gen" / "build", include / "build", "*.h")
    count += copy_tree(REPO / "build_config" / "build", include / "build", "*.h")
    # Chromium local forwarding headers (testing/gtest/... -> <gtest/...>);
    # base/gtest_prod_util.h includes them by path.
    count += copy_tree(REPO / "testing", include / "testing", "*.h")

    # --- partition_alloc headers (raw_ptr) ---------------------------------
    pa_src = REPO / "base" / "allocator" / "partition_allocator" / "src" / "partition_alloc"
    count += copy_tree(pa_src, include / "partition_alloc", ("*.h", "*.inc"))
    pa_buildflags = (
        REPO / "gen" / "base" / "allocator" / "partition_allocator" / "src"
        / "partition_alloc" / "buildflags.h"
    )
    if pa_buildflags.is_file():
        shutil.copy2(pa_buildflags, include / "partition_alloc" / "buildflags.h")

    # --- dependency headers and libraries ----------------------------------
    libs: list[str] = ["chromium_base.lib"]
    for name, directory in sorted(packages.items()):
        pkg_include = directory / "include"
        if pkg_include.is_dir():
            count += copy_tree(pkg_include, include)
        pkg_lib = directory / "lib"
        if pkg_lib.is_dir():
            for item in sorted(pkg_lib.glob("*.lib")):
                # gtest is only needed for its header (FRIEND_TEST macros).
                if name == "gtest":
                    continue
                shutil.copy2(item, lib / item.name)
                libs.append(item.name)

    shutil.copy2(library, lib / "chromium_base.lib")

    write_cmake_config(out, libs)
    write_pkg_config(out, libs)
    write_readme(out)

    total = sum(p.stat().st_size for p in out.rglob("*") if p.is_file())
    print(f"SDK written to {out}")
    print(f"  headers : {count}")
    print(f"  libs    : {len(libs)} ({total / (1024 * 1024):.1f} MB total)")
    print(f"  cmake   : lib/cmake/chromium-base/chromium-base-config.cmake")
    print(f"  pkgconf : lib/pkgconfig/chromium-base.pc")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())





