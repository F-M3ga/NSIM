-- NSIM - Npc Source Inspect Menu
includes("lib/commonlibsse-ng")

set_project("NSIM")
set_version("0.4.2")
set_license("MIT")
set_languages("c++23")

add_rules("mode.debug", "mode.releasedbg")

target("NSIM")
    add_rules("commonlibsse-ng.plugin", {
        name = "NSIM",
        author = "F-M3ga",
        description = "Npc Source Inspect Menu - where every part of an NPC comes from, what it overrides and what is wrong with it"
    })

    add_defines("NOMINMAX", "WIN32_LEAN_AND_MEAN", "_SILENCE_ALL_CXX17_DEPRECATION_WARNINGS")
    add_files("*.cpp")
    add_includedirs(".")
    add_syslinks("user32", "kernel32", "advapi32", "shell32", "psapi")
    set_pcxxheader("pch.h")
