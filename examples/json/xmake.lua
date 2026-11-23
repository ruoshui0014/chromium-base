-- Example: JSON manipulation with base::Value / base/json.
--
--   cd examples/json
--   xmake f -P . -m release --runtimes=MD -y
--   xmake -P .
--   xmake run -P .
--
-- (-P . because this example lives inside the library repository.)

set_project("chromium-base-json-demo")
set_version("1.0.0")
set_encodings("utf-8")
set_languages("cxx20")

-- Same default toolchain as the library (see base.lua's base_compiler option).
set_toolchains("clang-cl")

add_rules("mode.release", "mode.debug")

includes("../../base.lua")

target("json_demo", function () 
    set_kind("binary")
    add_files("main.cc")
    add_deps("chromium_base")
    -- Must match the CRT the library and xmake-repo packages use.
    set_runtimes("MD")
end)
