-- Example: consume the chromium_base source library from another xmake project.
--
-- This is the recommended integration: the consumer only has to include
-- base.lua and depend on the chromium_base target; all include dirs, defines,
-- compiler options, xmake-repo packages (abseil, BoringSSL, ...) and Windows
-- system libraries are exported by the library target.
--
--   cd examples/xmake-consumer
--   xmake f -m release --runtimes=MD -y
--   xmake build -y
--   xmake run

set_project("chromium-base-xmake-consumer")
set_version("1.0.0")

-- //base requires clang-cl (MSVC cannot compile it) and C++20.
set_toolchains("clang-cl")
set_languages("cxx20")
set_encodings("utf-8")

add_rules("mode.release", "mode.debug")

-- The library.  Everything below is inherited through add_deps().
includes("../../base.lua")

target("consumer", function () 
    set_kind("binary")
    add_files("main.cc")
    add_deps("chromium_base")
    -- Must match the runtime the library and the xmake-repo packages use
    -- (the clang-cl toolchain would otherwise default to /MT).
    set_runtimes("MD")
end)
