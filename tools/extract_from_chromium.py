#!/usr/bin/env python3
"""Extract the //base module of a Chromium checkout into this standalone repo.

The Windows/x64 source list is *not* hand written: it is read from the ninja
file that GN generated for the `//base:base` target of an existing
`out/clang_x64_release` build.  That is exactly the set of translation units
Chromium compiles for `target_os="win" target_cpu="x64" is_official_build=true`,
so the result is faithful to the real build, minus the trims documented below.

Trims (all of them correspond to a supported GN build argument combination):

  * enable_base_tracing = false
        drop base/trace_event/** and base/tracing/** (they require perfetto and
        protobuf) and compile base/trace_event/trace_event_stub.cc instead.
        This is the `else` branch of base/BUILD.gn, see around line 2520.
  * use_partition_alloc = false
        drop base/allocator/** and base/sampling_heap_profiler/**.  The
        partition_alloc *headers* are still vendored because base/memory/
        raw_ptr.h includes partition_alloc/pointers/raw_ptr.h unconditionally.
  * Rust components dropped: base/logging/rust_log_integration.cc.
  * base/json/json_reader.cc is replaced by a C++ only implementation
        (upstream routes the parser through Rust; the C++ JSONParser fallback
        that already exists upstream is used instead).

Usage:
    python tools/extract_from_chromium.py --src E:\\src\\chromium120.0.6099.299\\src
    python tools/extract_from_chromium.py --src ... --ninja out/clang_x64_release/obj/base/base.ninja
"""

from __future__ import annotations

import argparse
import re
import shutil
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent

# ---------------------------------------------------------------------------
# Which parts of //base are dropped from the build (paths are relative to
# the base/ directory).
# ---------------------------------------------------------------------------
DROP_PREFIXES = (
    "trace_event/",  # enable_base_tracing = false
    "tracing/",  # perfetto tracing service, needs libperfetto
    "allocator/",  # partition_alloc based allocator shims
    "sampling_heap_profiler/",  # partition_alloc based
)

# Dropped even though they live outside DROP_PREFIXES.
DROP_FILES = {
    "logging/rust_log_integration.cc",  # Rust
    "json/json_reader.cc",  # replaced by base/json/json_reader.cc in this repo
}

# Added because the upstream GN `else` branch adds them.
ADD_FILES = ("trace_event/trace_event_stub.cc",)

# Sources that //base depends on through separate GN targets (hence not present
# in base.ninja): cityhash (base::Hash), cityhash_v103 (base::PersistentHash),
# superfasthash (base::Hash(std::string)) and the base_static/win bits.
EXTRA_SOURCES = (
    "base/third_party/cityhash/city.cc",
    "base/third_party/cityhash_v103/src/city_v103.cc",
    # base::Hash() uses SuperFastHash; it is a C file in its own GN target.
    "base/third_party/superfasthash/superfasthash.c",
    # base_static: the switch name strings are referenced by base/command_line
    # users and by the task scheduler.
    "base/base_switches.cc",
    # //base/win:static_constants and the PEImage implementation used by
    # base/profiler/module_cache_win.cc and base/debug/handle_hooks_win.cc.
    "base/win/static_constants.cc",
    "base/win/pe_image.cc",
    # The only trace_event translation unit needed with ENABLE_BASE_TRACING=0:
    # base/memory/shared_memory_tracker.cc constructs MemoryAllocatorDumpGuid
    # unconditionally.
    "base/trace_event/memory_allocator_dump_guid.cc",
)

# Third party trees vendored verbatim (relative to <chromium>/third_party).
# Everything else that //base needs exists in xmake-repo and is consumed from
# there (see xmake.lua): abseil, zlib, double-conversion, boringssl, gtest.
# modp_b64 is not packaged, so it is vendored.
THIRD_PARTY_TREES = ("modp_b64",)

# Directories that used to be vendored and are now provided by xmake-repo
# packages; an extraction run removes stale copies.
REMOVED_TREES = (
    "third_party/abseil-cpp",
    "third_party/boringssl",
    "third_party/googletest",
    "third_party/zlib",
    "base/third_party/double_conversion",
)

# base/ headers whose tree is provided by an xmake-repo package instead.
HEADER_EXCLUDE_PREFIXES = ("base/third_party/double_conversion/",)

# Chromium's gtest/gmock forwarding headers (testing/...): kept, but rewritten to
# include the packaged headers.
TESTING_TREES = ("testing/gtest/include", "testing/gmock/include")

# Chromium prefixes third-party includes with the in-tree path.  When the same
# library comes from xmake-repo, the plain include name must be used instead.
INCLUDE_REWRITES = (
    (re.compile(r'#include "third_party/abseil-cpp/(absl/[^"]+)"'),
     r'#include "\1"'),
    (re.compile(r'#include "third_party/boringssl/src/include/(openssl/[^"]+)"'),
     r'#include <\1>'),
    (re.compile(r'#include "third_party/zlib/([^"]+)"'), r'#include <\1>'),
    (re.compile(
        r'#include "base/third_party/double_conversion/double-conversion/([^"]+)"'),
     r'#include <double-conversion/\1>'),
    (re.compile(
        r'#include "third_party/googletest/src/googletest/include/(gtest/[^"]+)"'),
     r'#include <\1>'),
    (re.compile(
        r'#include "third_party/googletest/src/googlemock/include/(gmock/[^"]+)"'),
     r'#include <\1>'),
)

# Chromium's build/ headers that //base includes.  build_config.h/buildflag.h
# are real upstream files, the *_buildflags.h ones are generated and are
# re-generated by tools/gen_config.py.  They are installed under build_config/
# (so the include path prefix "build/" is still provided) because "build/" is
# xmake's output directory in this repository.
BUILD_HEADERS = (
    "build/build_config.h",
    "build/buildflag.h",
)

PA_HEADER_ROOT = "base/allocator/partition_allocator/src/partition_alloc"

# ---------------------------------------------------------------------------
# Small source patches that make //base compile with the trims below.  They are
# applied here (instead of being edited by hand in base/) so that re-running
# this script against a pristine Chromium checkout reproduces this tree.
# Each entry is (path, original text, patched text); an entry whose patched text
# is already present is skipped, so the step is idempotent.
# ---------------------------------------------------------------------------
LOCAL_PATCHES = [
    (
        # base/process/memory.h aliases a PartitionAlloc constant outside of any
        # PA_BUILDFLAG guard, which does not compile with
        # use_partition_alloc = false.  base/process/kill_win.cc needs the value,
        # and it is a fixed Windows ABI constant (same as partition_alloc/oom.h).
        "base/process/memory.h",
        """#if BUILDFLAG(IS_WIN)
namespace win {

using partition_alloc::win::kOomExceptionCode;
""",
        """#if BUILDFLAG(IS_WIN)
namespace win {

#if PA_BUILDFLAG(USE_PARTITION_ALLOC)
using partition_alloc::win::kOomExceptionCode;
#else
// Trimmed build: PartitionAlloc is not linked, but the exception code is a
// Windows ABI constant that base/process/kill_win.cc still needs to recognize.
constexpr unsigned long kOomExceptionCode = 0xe0000008;
#endif
""",
    ),
]


def apply_local_patches() -> None:
    for rel, original, patched in LOCAL_PATCHES:
        path = REPO / rel
        text = path.read_text(encoding="utf-8")
        if patched in text:
            continue
        if original not in text:
            raise SystemExit(f"local patch anchor not found in {rel}")
        path.write_text(text.replace(original, patched, 1), encoding="utf-8")
        print(f"patched: {rel}")


def rewrite_includes() -> None:
    """Point in-tree third-party includes at the xmake-repo packages."""
    changed = 0
    for root in (REPO / "base", REPO / "testing"):
        for path in root.rglob("*"):
            if not path.is_file() or path.suffix not in (".h", ".cc", ".inc"):
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            new = text
            for pattern, replacement in INCLUDE_REWRITES:
                new = pattern.sub(replacement, new)
            if new != text:
                path.write_text(new, encoding="utf-8")
                changed += 1
    print(f"include rewrites : {changed} files")


def remove_stale_trees() -> None:
    for rel in REMOVED_TREES:
        path = REPO / rel
        if path.is_dir():
            shutil.rmtree(path)
        elif path.exists():
            path.unlink()


def read_ninja_sources(ninja_path: Path) -> list[str]:
    pattern = re.compile(r"^build obj/base/base/\S+\.obj: cxx (\S+)")
    sources = []
    for line in ninja_path.read_text(encoding="utf-8", errors="replace").splitlines():
        m = pattern.match(line)
        if m:
            sources.append(m.group(1).replace("../../", ""))
    if not sources:
        raise SystemExit(f"no sources found in {ninja_path}")
    return sorted(sources)


def copy_file(src: Path, dst: Path) -> None:
    dst.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dst)


def copy_tree(src: Path, dst: Path, skip_suffixes=(".pyc",)) -> int:
    count = 0
    for path in src.rglob("*"):
        if path.is_dir():
            continue
        if ".git" in path.parts or path.name.startswith("."):
            continue
        if path.suffix in skip_suffixes:
            continue
        rel = path.relative_to(src)
        copy_file(path, dst / rel)
        count += 1
    return count


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument(
        "--src",
        default=r"E:\src\chromium120.0.6099.299\src",
        help="Chromium src/ checkout",
    )
    ap.add_argument(
        "--ninja",
        default="out/clang_x64_release/obj/base/base.ninja",
        help="GN generated base.ninja, relative to --src",
    )
    args = ap.parse_args()

    chromium = Path(args.src)
    if not (chromium / "base" / "BUILD.gn").is_file():
        raise SystemExit(f"{chromium} does not look like a Chromium checkout")

    sources = read_ninja_sources(chromium / args.ninja)

    kept: list[str] = []
    dropped: list[str] = []
    for src in sources:
        rel = src[len("base/") :] if src.startswith("base/") else src
        if rel.startswith(DROP_PREFIXES) or rel in DROP_FILES:
            dropped.append(rel)
        else:
            kept.append(src)

    # ---------------------------------------------------------------- sources
    for src in kept:
        copy_file(chromium / src, REPO / src)
    for rel in ADD_FILES:
        copy_file(chromium / "base" / rel, REPO / "base" / rel)
    for src in EXTRA_SOURCES:
        copy_file(chromium / src, REPO / src)

    # ----------------------------------------------------------------- headers
    header_count = 0
    for path in (chromium / "base").rglob("*"):
        if not path.is_file() or path.suffix not in (".h", ".inc"):
            continue
        rel = path.relative_to(chromium)
        if str(rel).startswith(PA_HEADER_ROOT):
            continue  # vendored separately below
        if str(rel).startswith(HEADER_EXCLUDE_PREFIXES):
            continue  # provided by the double-conversion package
        copy_file(path, REPO / rel)
        header_count += 1

    for path in (chromium / PA_HEADER_ROOT).rglob("*.h"):
        rel = path.relative_to(chromium)
        copy_file(path, REPO / rel)
        header_count += 1

    for rel in BUILD_HEADERS:
        copy_file(chromium / rel, REPO / "build_config" / rel)

    apply_local_patches()

    # ------------------------------------------------------------- third party
    remove_stale_trees()
    for rel in THIRD_PARTY_TREES:
        src = chromium / "third_party" / rel
        if not src.exists():
            print(f"warning: missing {src}")
            continue
        dst = REPO / "third_party" / rel
        if dst.is_dir():
            shutil.rmtree(dst)
        elif dst.exists():
            dst.unlink()
        if src.is_file():
            copy_file(src, dst)
        else:
            copy_tree(src, dst)

    # Chromium's gtest/gmock forwarding headers (rewritten to the package).
    for rel in TESTING_TREES:
        src = chromium / rel
        dst = REPO / rel
        if dst.is_dir():
            shutil.rmtree(dst)
        copy_tree(src, dst)

    rewrite_includes()

    # Portability patches (MSVC/MinGW support).  Imported lazily so the module
    # stays a normal library that can be re-run on its own.
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import patch_portability
    patch_portability.main()

    # --------------------------------------------------------------- manifest
    manifest = REPO / "tools" / "base_sources_win_x64_release.txt"
    manifest.write_text(
        "# //base translation units for target_os=win target_cpu=x64, derived\n"
        "# from out/clang_x64_release/obj/base/base.ninja, after trimming.\n"
        + "\n".join(kept + ["base/" + r for r in ADD_FILES] + list(EXTRA_SOURCES))
        + "\n",
        encoding="utf-8",
    )

    print(f"base .cc kept     : {len(kept) + len(ADD_FILES)}")
    print(f"extra .cc         : {len(EXTRA_SOURCES)}")
    print(f"headers copied    : {header_count}")
    print(f"base .cc dropped  : {len(dropped)}")
    for rel in dropped:
        print(f"  - {rel}")
    print(f"manifest          : {manifest.relative_to(REPO)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())


