-- Example: a task / RunLoop sample built on the chromium_base source library.
--
--   cd examples/run_loop
--   xmake f -P . -m release --runtimes=MD -y
--   xmake -P .
--   xmake run -P .
--
-- (-P . is needed because this example lives inside the library repository;
--  without it xmake would use the repository's own xmake.lua.)
--
-- It consumes the library exactly like any other project would: include
-- base.lua, depend on chromium_base, and everything (headers, defines,
-- compiler flags, packages, system libs) comes along.

set_project("chromium-base-run-loop-demo")
set_version("1.0.0")
set_encodings("utf-8")
set_languages("cxx20")

-- Same default toolchain as the library itself (see base.lua's base_compiler
-- option); switch both together if you want msvc or mingw.
set_toolchains("clang-cl")

add_rules("mode.release", "mode.debug")

-- The library.
includes("../../base.lua")

-- The demo.
target("run_loop_demo", function () 
    set_kind("binary")
    add_files("main.cc")
    add_deps("chromium_base")
    -- Must match the CRT the library and the xmake-repo packages were built
    -- with (the clang-cl toolchain defaults to /MT otherwise).
    set_runtimes("MD")
end)

-- RunLoop + I/O demo (IOCP file read, IOCP socket recv, ThreadPool blocking
-- read).
target("io_demo", function () 
    set_kind("binary")
    add_files("io_main.cc")
    add_deps("chromium_base")
    set_runtimes("MD")
    add_syslinks("ws2_32")
end)
