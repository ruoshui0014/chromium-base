-- xmake.lua - build file for the standalone Chromium //base
--
-- Replaces the GN build of //base (base/BUILD.gn, 5472 lines) with a small
-- xmake project.  The compile flags are the ones GN emits for
-- target_os="win" target_cpu="x64" is_official_build=true, minus everything
-- that only exists for Chromium's own build (LTO/PGO, clang plugins, -Werror,
-- perfetto, PartitionAlloc, libc++).
--
-- Third-party dependencies
--   Every library //base needs was first looked up in xmake-repo
--   (`xrepo search <name>` / `xrepo info <name>`); the ones that exist are
--   consumed from there, pinned to the version Chromium 120 uses when
--   xmake-repo provides it:
--
--     abseil            20230802.1   (LTS release matching Chromium 120's DEPS)
--     zlib              v1.3.1
--     double-conversion v3.3.0
--     gtest             v1.14.0      (tests only; gmock included)
--     boringssl         2025.11.24
--
--   Only libraries that are *not* packaged were vendored:
--     third_party/modp_b64                (base64)
--     base/third_party/cityhash           (base::Hash)
--     base/third_party/cityhash_v103      (base::PersistentHash, hash stability)
--     base/third_party/superfasthash      (base::Hash(std::string))
--     base/third_party/nspr               (prtime, Chromium-local copy)
--     base/third_party/icu/icu_utf.h      (header-only UTF helpers)
--
-- Toolchain
--   clang-cl from Chromium's bundled LLVM is required (//base refuses to build
--   with MSVC, see the assert in base/BUILD.gn).  `xmake` looks for
--   clang-cl.exe on PATH; build.ps1 puts it there.  The MSVC headers/libraries
--   and the Windows SDK come from xmake's clang-cl toolchain, which loads the
--   Visual Studio environment.
--
-- Layout
--   base/          trimmed upstream sources (see tools/extract_from_chromium.py)
--   gen/           the *_buildflags.h headers GN used to generate
--   build_config/  Chromium's build/build_config.h + build/buildflag.h
--   build/         xmake output directory
--   shims/         link stubs for the trimmed tracing/PartitionAlloc support
--   testing/       Chromium's gtest/gmock forwarding headers
--   tests/         test suite
--
-- Usage
--   powershell -ExecutionPolicy Bypass -File build.ps1        (configure+build+tests)
--   xmake f -m release -y ; xmake -j 12                       (manual)

set_project("chromium-base")
set_version("120.0.6099.299")
set_xmakever("2.9.0")
set_languages("cxx20")
set_encodings("utf-8")
set_toolchains("clang-cl")

add_rules("mode.release", "mode.debug")

-- xmake-repo packages (checked with `xrepo search`/`xrepo info` first).
--
-- The CMake based packages (abseil, zlib, double-conversion, boringssl) are
-- built with the MSVC default runtime (/MD), so the targets below pin
-- runtimes = "MD" as well.  gtest is built by xmake itself and would otherwise
-- default to /MT for the clang-cl toolchain, hence the explicit
-- runtimes config for that package.
add_requires("abseil 20230802.1")
add_requires("zlib v1.3.1")
add_requires("double-conversion v3.3.0")
add_requires("boringssl 2025.11.24")
add_requires("gtest v1.14.0", {configs = {gmock = false, runtimes = "MD"}})

-- ---------------------------------------------------------------------------
-- Compile configuration shared by every target (equivalent of the GN
-- build/config/compiler:* configs plus the target-level flags of //base).
-- ---------------------------------------------------------------------------
local BASE_DEFINES = {
    -- base/build_config.h / Chromium platform macros
    "USE_AURA=1",
    "OFFICIAL_BUILD",
    "NDEBUG",
    "NVALGRIND",
    "DYNAMIC_ANNOTATIONS_ENABLED=0",
    -- Target-level define of //base:base (raw_ptr implementation selection).
    "IS_RAW_PTR_IMPL",
    -- build/config/win:win
    "_ATL_NO_OPENGL",
    "_CRT_NONSTDC_NO_WARNINGS",
    "_CRT_RAND_S",
    "_CRT_SECURE_NO_DEPRECATE",
    "_HAS_NODISCARD",
    "_SCL_SECURE_NO_DEPRECATE",
    "_SECURE_ATL",
    "_UNICODE",
    "_WINDOWS",
    "_WINSOCK_DEPRECATED_NO_WARNINGS",
    "_WIN32_WINNT=0x0A00",
    "CERT_CHAIN_PARA_HAS_EXTRA_FIELDS",
    "NOMINMAX",
    "NTDDI_VERSION=NTDDI_WIN11_GE",
    "PSAPI_VERSION=2",
    "UNICODE",
    "WIN32",
    "WIN32_LEAN_AND_MEAN",
    "WINAPI_FAMILY=WINAPI_FAMILY_DESKTOP_APP",
    "WINVER=0x0A00",
    "__STD_C",
    "__WRL_ENABLE_FUNCTION_STATICS__",
    -- Accepted by the unsafe-buffers clang plugin upstream; harmless here.
    "UNSAFE_BUFFERS_BUILD",
}

local BASE_INCLUDES = {
    ".",
    "gen",
    -- Chromium's build/build_config.h + build/buildflag.h.  They live under
    -- build_config/ because "build/" is xmake's output directory here.
    "build_config",
    -- partition_alloc headers (raw_ptr) and their generated buildflags.
    "base/allocator/partition_allocator/src",
    "gen/base/allocator/partition_allocator/src",
}

-- Flags of //base: they are applied to the library *and* to the tests, so that
-- e.g. the DCHECK/raw_ptr configuration is identical in both.
local BASE_CXXFLAGS = {
    "/GR-",                    -- no RTTI, same as GN
    "/utf-8",
    "/bigobj",                 -- //base is huge, mirrors /bigobj in GN
    "/Zc:twoPhase",
    "/Zc:sizedDealloc-",
    "/Oy-",
    "/Gy",
    "/Gw",
    "/Z7",
    "-fmsc-version=1934",      -- //base checks _MSC_VER, match VS2022 17.x
    "-fno-delete-null-pointer-checks",
    "-fno-strict-overflow",
    "-fcolor-diagnostics",
    "-fmerge-all-constants",
    "-Wno-unused-parameter",
    "-Wno-missing-field-initializers",
    "-Wno-invalid-offsetof",
    "-Wno-nullability-completeness",
    "-Wno-enum-compare-conditional",
    "-Wno-trigraphs",
}

-- Windows system libraries //base links against (base/BUILD.gn libs= for win
-- plus the defaults of //build/config/win).
local BASE_SYSLINKS = {
    "advapi32", "bcrypt", "cfgmgr32", "comdlg32", "crypt32", "dbghelp",
    "delayimp", "gdi32", "imm32", "kernel32", "mpr", "netapi32", "ntdll",
    "ole32", "oleacc", "oleaut32", "onecore", "pdh", "powrprof", "propsys",
    "psapi", "secur32", "setupapi", "shcore", "shell32", "shlwapi", "user32",
    "userenv", "uuid", "version", "wbemuuid", "windowsapp", "winmm",
    "winspool", "ws2_32", "wtsapi32",
}

-- Packages //base compiles against.  gtest is included even though it is a test
-- framework: base/gtest_prod_util.h (included by base/time/time.h and others)
-- includes <gtest/gtest_prod.h> just for the FRIEND_TEST_ALL_PREFIXES macro.
local BASE_PACKAGES = {"abseil", "zlib", "double-conversion", "boringssl", "gtest"}

rule("base_build_config")
    on_load(function (target)
        target:add("defines", BASE_DEFINES)
        target:add("includedirs", BASE_INCLUDES)
        target:add("cxxflags", BASE_CXXFLAGS)
        -- xmake-repo packages are built with the default dynamic CRT (/MD);
        -- the library and its tests must use the same runtime.
        target:set("runtimes", "MD")
    end)

-- ---------------------------------------------------------------------------
-- //base itself
-- ---------------------------------------------------------------------------
target("base")
    set_kind("static")
    add_rules("base_build_config")
    -- The trimmed source tree: every .cc that is present here is meant to be
    -- compiled.  The list is recorded in tools/base_sources_win_x64_release.txt.
    -- (`base/*.cc` is needed explicitly: "**" does not match the current
    -- directory, so check.cc/logging.cc/values.cc/... would otherwise be
    -- silently dropped.)
    add_files("base/*.cc", "base/**/*.cc")
    -- Libraries that xmake-repo does not provide (see the header comment).
    add_files(
        "third_party/modp_b64/modp_b64.cc",
        "base/third_party/superfasthash/superfasthash.c"
    )
    -- Link stubs for the trimmed tracing/PartitionAlloc support.
    add_files("shims/*.cc")
    add_packages(BASE_PACKAGES)
    add_syslinks(BASE_SYSLINKS)

-- ---------------------------------------------------------------------------
-- Tests
-- ---------------------------------------------------------------------------
target("base_tests")
    set_kind("binary")
    add_rules("base_build_config")
    add_files("tests/*.cc")
    add_deps("base")
    add_packages(BASE_PACKAGES)
    add_packages("gtest")
    add_syslinks(BASE_SYSLINKS)
    set_default(false)
    set_targetdir("build/tests")

-- A dependency free smoke test that can be run without googletest.
target("base_smoke")
    set_kind("binary")
    add_rules("base_build_config")
    add_files("tests/smoke/smoke.cc")
    add_deps("base")
    add_packages(BASE_PACKAGES)
    add_syslinks(BASE_SYSLINKS)
    set_default(false)
    set_targetdir("build/tests")




