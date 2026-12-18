add_rules("plugin.compile_commands.autoupdate", {outputdir = "."})
set_project("crimmusic")
set_languages("c++17")

add_requires("libsdl3", "nlohmann_json", "taglib", "stb")
add_requires("imgui", {configs = {sdl3 = true, sdl3_renderer = true}})


add_rules("mode.debug", "mode.release")

target("crimmusic")
    set_kind("binary")
    -- shared/ is also used by the iPhone app (see CMakeLists.txt)
    add_includedirs("desktop/include", "shared/include", "external")
    add_files("desktop/src/*.cpp")
    add_files("shared/src/*.cpp|stb_impl.cpp")
    add_files("shared/src/stb_impl.cpp", {optimize = "fastest"})
    add_syslinks("pthread", "dl", "m", "systemd")
    add_packages("libsdl3", "imgui", "nlohmann_json", "taglib", "stb")
    set_rundir("$(projectdir)")
