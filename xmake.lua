-- Tinvaak build. Targets:
--   tinvaak_core     static, pure C++23 (no RE::, no windows.h); builds on Windows and Linux
--   tinvaak_shared   static, IPC messages shared by plugin and listener; Windows and Linux
--   tinvaak_tests    doctest unit tests for core and shared; Windows and Linux
--   Tinvaak          SKSE plugin DLL (SE + AE + VR in one DLL); Windows only
--   TinvaakListener  speech listener exe (sherpa-onnx); Windows only
set_xmakever("3.0.0")

set_project("Tinvaak")
set_version("0.1.0")
set_license("MIT")

set_languages("c++23")
set_warnings("allextra")
set_encodings("utf-8")

add_rules("mode.debug", "mode.releasedbg")
set_defaultmode("releasedbg")

if is_plat("windows") then
    -- CommonLibSSE-NG (GPL-3.0-or-later with exceptions; see THIRD_PARTY.md). With
    -- COMMONLIB_PREBUILT=1 (build.bat sets it for releasedbg) it links the release's prebuilt
    -- library, which needs the MSVC it was built with (VS 2026); otherwise it builds from source.
    includes("lib/commonlibsse-ng")
end

add_requires("nlohmann_json v3.12.0")
add_requires("doctest 2.4.12")
if is_plat("windows") then
    add_requires("miniaudio 0.11.22")
end

target("tinvaak_core")
    set_kind("static")
    add_files("src/core/**.cpp")
    add_headerfiles("src/core/**.h")
    add_includedirs("src", { public = true })
    add_packages("nlohmann_json", { public = true })
    if is_plat("windows") then
        add_cxflags("/permissive-", "/Zc:preprocessor", { public = true })
        add_defines("NOMINMAX", { public = true })
    end
target_end()

target("tinvaak_shared")
    set_kind("static")
    add_files("src/shared/**.cpp")
    add_headerfiles("src/shared/**.h")
    add_deps("tinvaak_core", { public = true })
target_end()

target("tinvaak_tests")
    set_kind("binary")
    add_files("tests/core/**.cpp")
    add_includedirs("tests")
    add_deps("tinvaak_core", "tinvaak_shared")
    add_packages("doctest")
    set_rundir("$(projectdir)")
target_end()

if is_plat("windows") then
    target("Tinvaak")
        add_rules("commonlibsse-ng.plugin", {
            name = "Tinvaak",
            author = "Michael Leonard",
            description = "Voice control for spells, shouts, items, outfits and recitals"
        })
        add_deps("tinvaak_core", "tinvaak_shared")
        add_files("src/plugin/**.cpp")
        add_headerfiles("src/plugin/**.h")
        set_pcxxheader("src/plugin/pch.h")
        add_includedirs("lib/SKSEMenuFramework")
        add_packages("nlohmann_json")
        add_syslinks("user32", "advapi32", "shell32", "ole32")
    target_end()

    target("TinvaakListener")
        set_kind("binary")
        add_files("src/listener/**.cpp")
        add_headerfiles("src/listener/**.h")
        add_deps("tinvaak_core", "tinvaak_shared")
        add_packages("miniaudio")
        add_defines("WIN32_LEAN_AND_MEAN", "UNICODE", "_UNICODE")
        add_syslinks("user32", "advapi32", "ole32", "psapi")
        -- sherpa-onnx prebuilt C API, fetched by tools/fetch_deps.py
        add_includedirs("lib/sherpa-onnx/include")
        add_linkdirs("lib/sherpa-onnx/lib")
        add_links("sherpa-onnx-c-api")
        after_build(function (target)
            -- copy the sherpa-onnx and onnxruntime DLLs next to the exe
            for _, dll in ipairs(os.files(path.join(os.projectdir(), "lib/sherpa-onnx/lib/*.dll"))) do
                os.cp(dll, target:targetdir())
            end
            for _, dll in ipairs(os.files(path.join(os.projectdir(), "lib/sherpa-onnx/bin/*.dll"))) do
                os.cp(dll, target:targetdir())
            end
        end)
    target_end()
end
