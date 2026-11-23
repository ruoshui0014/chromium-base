-- chromium_base: consumable definition of the Chromium //base library.
--
-- This file is written so that it can be *included* from another xmake project:
--
--     -- consumer/xmake.lua
--     set_toolchains("clang-cl")          -- or msvc / mingw
--     set_languages("cxx20")
--     add_rules("mode.release")
--     includes("third_party/chromium-base/base.lua")
--
--     target("app")
--         set_kind("binary")
--         add_files("main.cc")
--         add_deps("chromium_base")
--
-- Rules for this file:
--   * no project-wide settings (set_project / set_toolchains / set_languages are
--     done by xmake.lua or the consumer) so including it cannot disturb the
--     consumer's project; the C++20 requirement is set on the target only.
--   * every path is absolute (derived from this file's directory), because
--     relative paths in xmake resolve against the *consumer's* project dir.
--   * the public interface (include dirs, defines, flags, packages, system
--     libs) is exported so `add_deps("chromium_base")` is all a consumer needs.
--   * the CRT is *not* hard-coded: it follows the consuming project (or
--     --base_runtimes=), because everything linked into the final binary,
--     including the xmake-repo packages, has to agree on it.
--
-- Supported compilers (all four verified, see tools/verify_toolchains.ps1):
--   * clang-cl   (LLVM, MSVC ABI)       xmake f --toolchain=clang-cl
--   * msvc       (cl.exe, MSVC ABI)     xmake f --toolchain=msvc
--   * gcc        (MinGW-w64, GNU ABI)   xmake f --toolchain=mingw
--   * clang      (MinGW target)         xmake f --toolchain=mingw --cc=clang --cxx=clang++
--
--   The MSVC ABI builds use the xmake-repo boringssl package.  MinGW has no
--   usable BoringSSL build, so the GNU ABI builds use the bundled Windows CNG
--   implementation (compat/openssl + compat/crypto_shim.cc) instead.

local ROOT = path.absolute(os.scriptdir())

-- The C++ standard is set on the target below, *not* here.  A project-scope
-- set_languages("cxx20") applies to every target defined after this file has
-- been included, i.e. it silently downgrades a consumer that builds with a
-- newer standard (xmake appends flags, so a C++23 consumer ended up with
-- "-std:c++latest ... /std:c++20").  Consuming projects must compile with
-- C++20 or newer; the library itself is always built as C++20.

-- ---------------------------------------------------------------------------
-- Compiler family detection
-- ---------------------------------------------------------------------------
-- The compiler family follows the configured xmake toolchain:
--   (default / clang-cl) -> MSVC ABI, clang-cl
--   msvc / cl            -> MSVC ABI, cl.exe
--   mingw                -> GNU ABI (gcc, or clang with a mingw target)
-- The compiler family is selected explicitly, because it cannot be derived
-- reliably from the toolchain inside this file:
--
--   xmake f --base_compiler=clang-cl   (default; MSVC ABI, clang-cl)
--   xmake f --base_compiler=msvc       (MSVC ABI, cl.exe)
--   xmake f --base_compiler=mingw      (GNU ABI: gcc, or clang with mingw)
--
-- build.ps1 / tools/verify_toolchains.ps1 pass this together with
-- --toolchain=; consumers that select a toolchain with set_toolchains() must
-- pass the matching --base_compiler= as well (documented in README).
option("base_compiler", function () 
    set_default("clang-cl")
    set_values("clang-cl", "msvc", "mingw")
    set_description("Compiler family used to build chromium_base")
end)

local configured_toolchain = (get_config("base_compiler") or "clang-cl"):lower()
local is_gnu = (configured_toolchain == "mingw")
local is_msvc_cl = (configured_toolchain == "msvc")
local is_clang_cl = not is_gnu and not is_msvc_cl

-- CRT of the archive.  This must match the CRT of the final binary, and the
-- xmake-repo packages are built with whatever runtime the consuming project
-- uses, so the library follows the project instead of hard-coding /MD:
--
--   * empty (default) -> inherit the consuming project's runtime.  The
--     standalone build passes --runtimes=MD (build.ps1, README) and a /MT
--     consumer such as a Node/V8 addon project keeps its static CRT.
--   * "MD"/"MT"/...   -> force a value for this target only (the packages then
--     still follow the project, so this is only useful when they agree).
--
-- Mixing runtimes produces a link error per object ("LNK2038: RuntimeLibrary
-- mismatch"), which is how this used to fail when the library was included by
-- an /MT project.
option("base_runtimes", function () 
    set_default("")
    set_values("", "MT", "MTd", "MD", "MDd")
    set_description("CRT for chromium_base (empty = follow the consumer project)")
end)

-- ---------------------------------------------------------------------------
-- Crypto backend
-- ---------------------------------------------------------------------------
-- //base only needs MD5, SHA-1, SHA-256, RAND_bytes and CRYPTO_memcmp.  There
-- are two ways to get them:
--
--   boringssl (default) -> the xmake-repo boringssl package (MSVC ABI only).
--   cng                 -> the bundled Windows CNG implementation in compat/
--                          (always used by the MinGW toolchains, which have no
--                          usable BoringSSL build).
--
-- A consumer that already ships BoringSSL in the final binary must select cng:
-- a Node addon links node.lib, whose import member exports the whole OpenSSL
-- surface, and a second copy produces one LNK2005 per symbol.
option("base_crypto", function () 
    set_default("boringssl")
    set_values("boringssl", "cng")
    set_description("Crypto backend for chromium_base: boringssl | cng")
end)

local crypto_backend = (get_config("base_crypto") or "boringssl"):lower()
local use_shim_crypto = is_gnu or crypto_backend == "cng"

-- ---------------------------------------------------------------------------
-- Third-party dependencies: prefer xmake-repo, pin what Chromium 120 uses.
-- ---------------------------------------------------------------------------
add_requires("abseil 20230802.1")
add_requires("zlib v1.3.1")
add_requires("double-conversion v3.3.0")
-- gtest is needed at compile time even for the library: base/gtest_prod_util.h
-- (pulled in by base/time/time.h and others) includes <gtest/gtest_prod.h>.
add_requires("gtest v1.14.0", {configs = {gmock = false}})
if not use_shim_crypto then
    add_requires("boringssl 2025.11.24")
end

local BASE_PACKAGES = {"abseil", "zlib", "double-conversion", "gtest"}
if not use_shim_crypto then
    table.insert(BASE_PACKAGES, "boringssl")
end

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
    "/Gy",
    "/Gw",
    "/Z7",
    "-fmerge-all-constants",
    "-Wno-unused-parameter",
    "-Wno-missing-field-initializers",
    "-Wno-invalid-offsetof",
    "-Wno-nullability-completeness",
    "-Wno-enum-compare-conditional",
    "-Wno-trigraphs",
}

local PRIVATE_MSVC_FLAGS = {
    "/Oy-",
    "/Zc:twoPhase",
}

local PRIVATE_MSVC_CL_FLAGS = {
    -- //base macros rely on __VA_OPT__ (conforming preprocessor) and
    -- PartitionAlloc checks __cplusplus.
    "/Zc:preprocessor",
    "/Zc:__cplusplus",
}

local PRIVATE_CLANG_CL_FLAGS = {
    "-fmsc-version=1934",   -- //base checks _MSC_VER, match VS2022 17.x
}

local PRIVATE_GNU_FLAGS = {
    "-fno-rtti",
    "-fno-strict-overflow",
    "-fno-delete-null-pointer-checks",
    "-fdebug-prefix-map=" .. ROOT .. "=.",
    "-Wno-attributes",
    "-Wno-unknown-pragmas",
    "-Wno-deprecated-declarations",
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

local PUBLIC_MSVC_FLAGS = {
    -- No /std: flag here: the target below is built as C++20 via
    -- set_languages(), and exporting a standard would override (downgrade) a
    -- consumer that builds with C++23.  C++20 is the minimum this interface
    -- requires.
    "/GR-",                  -- Chromium builds without RTTI; base types have none
    "/Zc:sizedDealloc-",     -- matches Chromium's operator new/delete configuration
    "/bigobj",               -- //base translation units/headers are huge
    "/utf-8",                -- source and string literals are UTF-8
}
if is_msvc_cl then
    table.insert(PUBLIC_MSVC_FLAGS, "/Zc:preprocessor")
    table.insert(PUBLIC_MSVC_FLAGS, "/Zc:__cplusplus")
end

local PUBLIC_GNU_FLAGS = {
    -- Same as above: no -std= flag, C++20 is only the minimum requirement.
    "-fno-rtti",
    "-fms-extensions",       -- __try/__except, __uuidof, __declspec
    "-Wno-attributes",
    "-Wno-unknown-pragmas",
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
-- Sources
-- ---------------------------------------------------------------------------
-- mingw-w64's Windows Runtime ABI headers are unusable from C++ (they
-- specialize IReference<BYTE> and IReference<boolean>, which are the same type),
-- so these three WinRT-only translation units cannot be compiled with a GNU
-- toolchain.  They are the only files that need them.
local GNU_UNSUPPORTED_SOURCES = {
    path.join(ROOT, "base/win/vector.cc"),
    path.join(ROOT, "base/win/win_util.cc"),
    path.join(ROOT, "base/win/winrt_storage_util.cc"),
}

-- ---------------------------------------------------------------------------
-- The library target
-- ---------------------------------------------------------------------------
target("chromium_base", function () 
    set_kind("static")
    -- //base is a generic name; the library file is chromium_base.lib so it can
    -- sit next to other projects' libs without clashing.
    set_basename("chromium_base")

    -- The library itself is always C++20 (target scope, so it does not change
    -- the standard of the including project).
    set_languages("cxx20")

    -- Follow the consumer's CRT unless --base_runtimes= asks for a specific
    -- one; see the option above.
    local base_runtimes = get_config("base_runtimes")
    if base_runtimes and base_runtimes ~= "" and not is_gnu then
        set_runtimes(base_runtimes)
    end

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

    if not is_gnu then
        -- The CRT is inherited from the project (see above) so that this
        -- archive matches both the final binary and the xmake-repo packages.
        add_cxxflags(PRIVATE_MSVC_FLAGS)
        if is_msvc_cl then
            add_cxxflags(PRIVATE_MSVC_CL_FLAGS)
        end
        if is_clang_cl then
            add_cxxflags(PRIVATE_CLANG_CL_FLAGS)
        end
    else
        add_cxxflags(PRIVATE_GNU_FLAGS)
        remove_files(GNU_UNSUPPORTED_SOURCES)
    end

    if use_shim_crypto then
        -- No BoringSSL build: use the bundled CNG implementation instead
        -- (exactly what the MinGW toolchains already use).
        --
        -- These include dirs stay private.  --base_crypto=cng is selected by
        -- consumers that already ship a real BoringSSL, and putting the shim in
        -- front of their <openssl/...> path mixes two header sets: <openssl/base.h>
        -- would come from the shim while <openssl/err.h> comes from the real
        -- BoringSSL ("unknown type name 'CRYPTO_THREADID'", "unknown type name
        -- 'OPENSSL_INLINE'").  MSVC-ABI consumers therefore use their own
        -- BoringSSL headers; GNU consumers get the shim exported below because
        -- their build has no BoringSSL at all.
        add_includedirs(path.join(ROOT, "compat"))
        add_files(path.join(ROOT, "compat/crypto_shim.cc"))
        if is_gnu then
            -- mingw-w64 lacks usable <wrl/implements.h>, <atldef.h> and
            -- <mdmregistration.h>; these stand-ins must not shadow the real
            -- Windows SDK / MSVC headers, so they live in their own directory
            -- and are only visible to GNU ABI builds.
            add_includedirs(path.join(ROOT, "compat/mingw"))
        end
    end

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
    if not is_gnu then
        add_cxxflags(PUBLIC_MSVC_FLAGS, {public = true})
    else
        add_cxxflags(PUBLIC_GNU_FLAGS, {public = true})
    end
    if use_shim_crypto and is_gnu then
        -- GNU builds have no BoringSSL of their own, so consumers need the shim
        -- headers to include base/rand_util.h, base/hash/md5_boringssl.h, ...
        -- MSVC-ABI consumers in cng mode already bring their own BoringSSL
        -- headers (that is why cng mode is selected), see the private block
        -- above.
        add_includedirs(path.join(ROOT, "compat"), {public = true})
        add_includedirs(path.join(ROOT, "compat/mingw"), {public = true})
    end
    add_packages(BASE_PACKAGES, {public = true})
    add_syslinks(BASE_SYSLINKS, {public = true})
end)
