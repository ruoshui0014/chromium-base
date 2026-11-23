-- chromium_base: consumable definition of the Chromium //base library.
--
-- This file is written so that it can be *included* from another xmake project:
--
--     -- consumer/xmake.lua
--     set_toolchains("clang-cl")          -- //base requires clang-cl
--     set_languages("cxx20")
--     add_rules("mode.release")
--     includes("third_party/chromium-base/base.lua")
--
--     target("app")
--         set_kind("binary")
--         add_files("main.cc")
--         add_deps("chromium_base")
--         set_runtimes("MD")              -- must match the library, see below
--
-- Rules for this file:
--   * no project-wide settings (set_project / set_toolchains / set_languages are
--     done by xmake.lua or the consumer) so including it cannot disturb the
--     consumer's project; the one exception is the C++20 requirement, which is
--     set here because //base headers need it.
--   * every path is absolute (derived from this file's directory), because
--     relative paths in xmake resolve against the *consumer's* project dir.
--   * the public interface (include dirs, defines, flags, packages, system
--     libs) is exported with {public = true} so `add_deps("chromium_base")` is
--     all a consumer needs.

local ROOT = path.absolute(os.scriptdir())

set_languages("cxx20")

-- ---------------------------------------------------------------------------
-- Third-party dependencies: prefer xmake-repo, pin what Chromium 120 uses.
-- ---------------------------------------------------------------------------
add_requires("abseil 20230802.1")
add_requires("zlib v1.3.1")
add_requires("double-conversion v3.3.0")
add_requires("boringssl 2025.11.24")
-- gtest is needed at compile time even for the library: base/gtest_prod_util.h
-- (pulled in by base/time/time.h and others) includes <gtest/gtest_prod.h>.
-- It is built by xmake and would default to /MT, hence the explicit runtime.
add_requires("gtest v1.14.0", {configs = {gmock = false, runtimes = "MD"}})

local BASE_PACKAGES = {"abseil", "zlib", "double-conversion", "boringssl", "gtest"}

-- ---------------------------------------------------------------------------
-- Private compile configuration (only needed to compile the library itself).
-- ---------------------------------------------------------------------------
local PRIVATE_DEFINES = {
    "USE_AURA=1",
    "NVALGRIND",
    "_ATL_NO_OPENGL",
    "_CRT_NONSTDC_NO_WARNINGS",
    "_CRT_RAND_S",
    "_CRT_SECURE_NO_DEPRECATE",
    "_HAS_NODISCARD",
    "_SCL_SECURE_NO_DEPRECATE",
    "_SECURE_ATL",
    "_WINDOWS",
    "_WINSOCK_DEPRECATED_NO_WARNINGS",
    "CERT_CHAIN_PARA_HAS_EXTRA_FIELDS",
    "PSAPI_VERSION=2",
    "WIN32",
    "WINAPI_FAMILY=WINAPI_FAMILY_DESKTOP_APP",
    "__STD_C",
    "__WRL_ENABLE_FUNCTION_STATICS__",
    -- Accepted by the unsafe-buffers clang plugin upstream; harmless here.
    "UNSAFE_BUFFERS_BUILD",
}

local PRIVATE_CXXFLAGS = {
    "/Zc:twoPhase",          -- duplicated in the public set on purpose
    "/Oy-",
    "/Gy",
    "/Gw",
    "/Z7",
    "-fmsc-version=1934",    -- //base checks _MSC_VER, match VS2022 17.x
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

-- ---------------------------------------------------------------------------
-- Public interface: what a consumer must compile/link with to use //base
-- without ODR / ABI surprises.  These mirror what Chromium sets globally.
-- ---------------------------------------------------------------------------
local PUBLIC_DEFINES = {
    -- base/dcheck_is_on.h keys off NDEBUG and OFFICIAL_BUILD; inline header code
    -- must be compiled exactly like the library.
    "NDEBUG",
    "OFFICIAL_BUILD",
    "DYNAMIC_ANNOTATIONS_ENABLED=0",
    "IS_RAW_PTR_IMPL",
    -- build/config/win:win -- base headers pull in <windows.h>.
    "_WIN32_WINNT=0x0A00",
    "NTDDI_VERSION=NTDDI_WIN11_GE",
    "NOMINMAX",
    "UNICODE",
    "WIN32_LEAN_AND_MEAN",
    "WINVER=0x0A00",
    "_UNICODE",
}

local PUBLIC_CXXFLAGS = {
    -- //base headers require C++20 (std::span, <=>, designated initializers).
    -- Exported so that consumers compile headers exactly like the library.
    "/std:c++20",
    "/GR-",                  -- Chromium builds without RTTI; base types have none
    "/Zc:sizedDealloc-",     -- matches Chromium's operator new/delete configuration
    "/Zc:twoPhase",
    "/bigobj",               -- //base translation units/headers are huge
    "/utf-8",                -- source and string literals are UTF-8
}

-- Windows system libraries //base needs at link time.
local BASE_SYSLINKS = {
    "advapi32", "bcrypt", "cfgmgr32", "comdlg32", "crypt32", "dbghelp",
    "delayimp", "gdi32", "imm32", "kernel32", "mpr", "netapi32", "ntdll",
    "ole32", "oleacc", "oleaut32", "onecore", "pdh", "powrprof", "propsys",
    "psapi", "secur32", "setupapi", "shcore", "shell32", "shlwapi", "user32",
    "userenv", "uuid", "version", "wbemuuid", "windowsapp", "winmm",
    "winspool", "ws2_32", "wtsapi32",
}

-- ---------------------------------------------------------------------------
-- The library target
-- ---------------------------------------------------------------------------
target("chromium_base")
    set_kind("static")
    -- //base is a generic name; the library file is chromium_base.lib so it can
    -- sit next to other projects' libs without clashing.
    set_basename("chromium_base")
    -- xmake-repo packages are built with the dynamic CRT; keep everything on
    -- /MD (a consumer must use the same runtime, see README).
    set_runtimes("MD")

    -- Sources: the trimmed //base tree plus the libraries xmake-repo cannot
    -- provide (see README).  Absolute paths keep this file location agnostic.
    add_files(
        path.join(ROOT, "base/*.cc"),
        path.join(ROOT, "base/**/*.cc"),
        path.join(ROOT, "third_party/modp_b64/modp_b64.cc"),
        path.join(ROOT, "base/third_party/superfasthash/superfasthash.c"),
        path.join(ROOT, "shims/*.cc")
    )

    -- Private configuration
    add_defines(PRIVATE_DEFINES)
    add_cxxflags(PRIVATE_CXXFLAGS)
    add_packages(BASE_PACKAGES)

    -- Public configuration: exported to anything that does
    -- add_deps("chromium_base").
    add_includedirs(
        ROOT,                                              -- base/..., third_party/...
        path.join(ROOT, "gen"),                            -- base/*_buildflags.h
        path.join(ROOT, "build_config"),                   -- build/build_config.h
        path.join(ROOT, "base/allocator/partition_allocator/src"),
        path.join(ROOT, "gen/base/allocator/partition_allocator/src"),
        {public = true}
    )
    add_defines(PUBLIC_DEFINES, {public = true})
    add_cxxflags(PUBLIC_CXXFLAGS, {public = true})
    add_packages(BASE_PACKAGES, {public = true})
    add_syslinks(BASE_SYSLINKS, {public = true})

