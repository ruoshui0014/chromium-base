#!/usr/bin/env python3
"""Report what this trimmed //base copy contains relative to an upstream checkout.

    python tools/base_completeness.py --upstream E:/src/chromium120.0.6099.299/src

The trim follows the Windows-release GN target closure (no tracing, no
PartitionAlloc, no other platforms, no tests), so "missing" files are expected;
this script turns that expectation into concrete numbers per category.
"""

from __future__ import annotations

import argparse
import re
from collections import Counter, defaultdict
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
OURS = REPO / "base"

# Files this project re-implements or replaces instead of copying.
REPLACED = {
    "base/win/atl_throw.cc",  # ATL shim for MinGW lives in compat/
}

PLATFORM_DIRS = {"android", "apple", "fuchsia", "mac", "posix", "nix", "starboard"}
FEATURE_OFF = {
    "trace_event": "tracing disabled",
    "tracing": "tracing disabled",
    "allocator": "PartitionAlloc disabled",
    "profiler": "profiler disabled",
    "metrics": "metrics disabled",
    "sampling_heap_profiler": "sampling heap profiler disabled",
    "i18n": "i18n disabled",
}
TEST_RE = re.compile(r"(^test/)|(_unittest\.cc$)|(_perftest\.cc$)|(_fuzzer\.cc$)|(_test\.cc$)")
PLATFORM_SUFFIX_RE = re.compile(
    r"_(posix|linux|mac|android|fuchsia|apple|ios|nacl|starboard|uwp)\.cc$"
)


def category(rel: str) -> str:
    if rel in REPLACED:
        return "replaced by this project"
    if TEST_RE.search(rel):
        return "tests / fuzzers / perftests"
    top = rel.split("/")[0]
    if top in PLATFORM_DIRS or PLATFORM_SUFFIX_RE.search(rel):
        return "other platforms"
    if top in FEATURE_OFF:
        return FEATURE_OFF[top]
    return "other"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--upstream",
        default=r"E:\src\chromium120.0.6099.299\src",
        help="Chromium src/ checkout that contains base/",
    )
    parser.add_argument(
        "--manifest",
        default="tools/base_sources_win_x64_release.txt",
        help="translation-unit list produced by the extraction (optional)",
    )
    args = parser.parse_args()

    upstream_base = Path(args.upstream) / "base"
    if not upstream_base.is_dir():
        raise SystemExit(f"not a Chromium checkout: {upstream_base}")

    def listing(root: Path, suffix: str) -> set[str]:
        return {
            p.relative_to(root).as_posix()
            for p in root.rglob(f"*{suffix}")
            if p.is_file()
        }

    up_cc, our_cc = listing(upstream_base, ".cc"), listing(OURS, ".cc")
    up_h, our_h = listing(upstream_base, ".h"), listing(OURS, ".h")

    missing_cc = sorted(up_cc - our_cc)
    missing_h = sorted(up_h - our_h)

    print(f"upstream //base: {len(up_cc)} .cc, {len(up_h)} .h")
    print(f"this tree      : {len(our_cc)} .cc, {len(our_h)} .h")
    print(f"missing        : {len(missing_cc)} .cc, {len(missing_h)} .h")

    groups: dict[str, list[str]] = defaultdict(list)
    for rel in missing_cc:
        groups[category(rel)].append(rel)
    print("\nmissing .cc by category:")
    for name, files in sorted(groups.items(), key=lambda kv: -len(kv[1])):
        print(f"  {len(files):5d}  {name}")
        for sample in files[:3]:
            print(f"           {sample}")
        if len(files) > 3:
            print("           ...")

    # "other" is the only bucket that may hide real gaps; list it in full.
    if "other" in groups:
        print(f"\nall {len(groups['other'])} files in the 'other' bucket:")
        for rel in groups["other"]:
            print(f"  {rel}")

    # Optional: compare the on-disk tree against the translation units that are
    # actually built, to catch sources that were copied but never compiled.
    if args.manifest:
        manifest = Path(args.manifest)
        built = {
            line.strip()[len("base/"):]
            for line in manifest.read_text(encoding="utf-8").splitlines()
            if line.strip().startswith("base/") and line.strip().endswith(".cc")
        }
        not_built = sorted(our_cc - built)
        print(f"\n.cc present but not in the build list: {len(not_built)}")
        for rel in not_built:
            print(f"  {rel}")
        missing_on_disk = sorted(built - our_cc)
        print(f".cc in the build list but not on disk: {len(missing_on_disk)}")
        for rel in missing_on_disk:
            print(f"  {rel}")

    # Windows-relevant files that are not tests and not other platforms are the
    # interesting ones: they either belong to a feature this build disables or
    # are genuine gaps.
    interesting = [
        rel
        for rel in missing_cc
        if rel.split("/")[0] == "win" and category(rel) == "other"
    ]
    if interesting:
        print(f"\nmissing under base/win (not tests): {len(interesting)}")
        for rel in interesting:
            print(f"  {rel}")

    if missing_h:
        print(f"\nmissing headers: {len(missing_h)}")
        for rel in missing_h:
            print(f"  {rel}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
