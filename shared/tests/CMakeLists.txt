add_executable(supergame-shared-tests
    test_bullets.cpp
    test_coop_sim.cpp
    test_debug_hooks.cpp
    test_flat_world.cpp
    test_formation.cpp
    test_pvp_sim.cpp
    test_rail_world.cpp
    test_wire.cpp
)

target_link_libraries(supergame-shared-tests PRIVATE
    supergame-shared
    testing::main
    supergame-warnings
)

# Under Emscripten (the `web` preset) this runs in node, via the toolchain's
# CROSSCOMPILING_EMULATOR; a non-zero return from main() is node's exit code.
# One CTest entry for the whole binary rather than one per case: the harness
# already reports per-case pass/fail on stdout, and a single test keeps
# `ctest` output readable while still failing the build on any bad check.
add_test(NAME shared-sim COMMAND supergame-shared-tests)
