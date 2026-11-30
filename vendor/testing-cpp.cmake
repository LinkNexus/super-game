# testing-cpp (https://github.com/LinkNexus/testing-cpp): the header-only test
# harness both test binaries use, vendored as a git submodule. Its CMakeLists
# defines `testing::testing` (the header) and `testing::main` (the header plus
# main(), like gtest_main). As a subproject it builds no tests and installs
# nothing.

if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/vendor/testing-cpp/CMakeLists.txt)
    message(FATAL_ERROR
        "vendor/testing-cpp is empty - run `git submodule update --init vendor/testing-cpp`")
endif()

# Already their defaults as a subproject; spelled out so a cached ON can't sneak in.
set(TESTING_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(TESTING_CPP_INSTALL OFF CACHE BOOL "" FORCE)

# SYSTEM: its header's warnings aren't ours to fail -Werror on (see json.cmake).
add_subdirectory(vendor/testing-cpp SYSTEM)
