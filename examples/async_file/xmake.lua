-- Example: asynchronous file reading with base::FileProxy + RunLoop.
--
--   cd examples/async_file
--   xmake f -P . -m release --runtimes=MD -y
--   xmake -P .
--   xmake run -P .
--
-- (-P . because this example lives inside the library repository.)

set_project("chromium-base-async-file-demo")
set_version("1.0.0")
set_encodings("utf-8")
set_languages("cxx20")

-- Same default toolchain as the library (see base.lua's base_compiler option).
set_toolchains("clang-cl")

add_rules("mode.release", "mode.debug")

-- The library.
includes("../../base.lua")

target("async_file_demo", function () 
    set_kind("binary")
    add_files("main.cc", "async_file_reader.cc")
    add_deps("chromium_base")
    -- Must match the CRT the library and xmake-repo packages use.
    set_runtimes("MD")
end)
