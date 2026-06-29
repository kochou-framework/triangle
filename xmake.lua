set_xmakever("3.0.0")
set_project("example")
set_languages("c++23")
set_warnings("all")

add_rules("mode.debug", "mode.release")
if is_plat("windows") then
    add_cxxflags("-EHs-c-", "-GR-", {force = true})
else
    add_cxxflags("-fno-exceptions", "-fno-rtti", {force = true})
end

includes("kochou")
includes("ktl")

includes("kochou-registry/metal_window")
includes("kochou-registry/example_dynamic_pipeline")
includes("kochou-registry/example_dynamic_rendering")

-- target
target("example")
    add_deps("kochou")
    add_deps("ktl")

    add_deps("kochou_registry_metal_window")
    add_deps("kochou_registry_example_dynamic_pipeline")
    add_deps("kochou_registry_example_dynamic_rendering")

    set_kind("binary")
    add_files("main.cpp")
    set_default(true)
