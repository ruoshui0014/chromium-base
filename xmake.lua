-- xmake.lua - project file for the standalone Chromium //base
--
-- The library itself is defined in base.lua, which is written to be included by
-- *other* xmake projects as well (see "鐞氼偄鍙炬禒鏍€嶉惄顔诲▏閻? in README.md).  This file
-- only adds the project-wide settings and the test targets.
--
-- Replaces the GN build of //base (base/BUILD.gn, 5472 lines).  The compile
-- flags are the ones GN emits for
-- target_os="win" target_cpu="x64" is_official_build=true, minus everything
-- that only exists for Chromium's own build (LTO/PGO, clang plugins, -Werror,
-- perfetto, PartitionAlloc, libc++).
--
-- Third-party dependencies: every library //base needs was first looked up in
-- xmake-repo (see base.lua); only libraries that are not packaged are vendored.
--
-- Toolchain: clang-cl from Chromium's bundled LLVM is required (//base refuses
-- to build with MSVC, see the assert in base/BUILD.gn).  `xmake` looks for
-- clang-cl.exe on PATH; build.ps1 puts it there.  The MSVC headers/libraries
-- and the Windows SDK come from xmake's clang-cl toolchain, which loads the
-- Visual Studio environment.
--
-- Usage
--   powershell -ExecutionPolicy Bypass -File build.ps1        (configure+build+tests)
--   xmake f -m release -y ; xmake -j 12                       (manual)

set_project("chromium-base")
set_version("120.0.6099.299")
set_xmakever("2.9.0")
set_encodings("utf-8")
set_languages("cxx20")

-- The library follows the project's CRT (see base.lua).  Standalone builds are
-- documented as /MD because build.ps1 passes --runtimes=MD; keep that as the
-- default here as well, while still honouring an explicit --runtimes= so that
-- packages and targets cannot end up on different CRTs (LNK2038).
if not get_config("runtimes") then
    set_runtimes("MD")
end

add_rules("mode.release", "mode.debug")

-- Defines the `base_compiler` option, target("chromium_base") and its
-- dependencies.
includes("base.lua")

-- With the CNG backend, compat/ (the BoringSSL stand-in headers) is private to
-- the library so that it never shadows a consumer's real BoringSSL.  The tests
-- in this repository include <openssl/...> themselves, so they need it.
-- External consumers that use base/rand_util.h or base/hash/md5_boringssl.h
-- without a BoringSSL of their own must add <repo>/compat to their own include
-- path as well.
if (get_config("base_crypto") or "boringssl") == "cng" then
    add_includedirs(path.join(os.scriptdir(), "compat"), {public = true})
end

-- Toolchain follows --base_compiler (which base.lua also reads); clang-cl is
-- the default because //base requires it on Windows.
local base_compiler = (get_config("base_compiler") or "clang-cl"):lower()
if base_compiler == "msvc" then
    set_toolchains("msvc")
elseif base_compiler == "mingw" then
    set_toolchains("mingw")
else
    set_toolchains("clang-cl")
end

-- ---------------------------------------------------------------------------
-- Tests (not part of the consumable library)
-- ---------------------------------------------------------------------------
target("base_tests", function () 
    set_kind("binary")
    add_files("tests/*.cc")
    add_deps("chromium_base")
    add_syslinks("dbghelp")
    set_runtimes("MD")
    set_default(false)
    set_targetdir("build/tests")
end)

-- A dependency free smoke test that can be run without googletest.
target("base_smoke", function () 
    set_kind("binary")
    add_files("tests/smoke/smoke.cc")
    add_deps("chromium_base")
    set_runtimes("MD")
    set_default(false)
    set_targetdir("build/tests")
end)

-- base::RunLoop task sample (also available as a standalone project in
-- examples/run_loop).
target("base_run_loop_demo", function () 
    set_kind("binary")
    add_files("examples/run_loop/main.cc")
    add_deps("chromium_base")
    set_runtimes("MD")
    set_default(false)
    set_targetdir("build/tests")
end)

-- RunLoop + I/O sample: IOCP file read, IOCP socket recv, ThreadPool blocking
-- read (examples/run_loop/io_main.cc).
target("base_io_demo", function () 
    set_kind("binary")
    add_files("examples/run_loop/io_main.cc")
    add_deps("chromium_base")
    set_runtimes("MD")
    add_syslinks("ws2_32")
    set_default(false)
    set_targetdir("build/tests")
end)

-- Asynchronous file reading with base::FileProxy (examples/async_file).
target("base_async_file_demo", function () 
    set_kind("binary")
    add_files("examples/async_file/*.cc")
    add_includedirs(".", {public = true})
    add_deps("chromium_base")
    set_runtimes("MD")
    set_default(false)
    set_targetdir("build/tests")
end)

-- JSON manipulation with base::Value / base/json (examples/json).
target("base_json_demo", function () 
    set_kind("binary")
    add_files("examples/json/main.cc")
    add_deps("chromium_base")
    set_runtimes("MD")
    set_default(false)
    set_targetdir("build/tests")
end)
