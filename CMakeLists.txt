cmake_minimum_required(VERSION 3.16)
project(actree C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

add_compile_options(-Wall -Wextra)

# --- Coverage (opt-in: cmake -DACTREE_COVERAGE=ON) ------------------
# Instruments the library and the tests. Use scripts/coverage.sh to build,
# run, and report. Clang uses source-based coverage (llvm-cov); GCC uses gcov.
option(ACTREE_COVERAGE "Enable code-coverage instrumentation" OFF)
if(ACTREE_COVERAGE)
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options(-fprofile-instr-generate -fcoverage-mapping -O0 -g)
    add_link_options(-fprofile-instr-generate -fcoverage-mapping)
  elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_compile_options(--coverage -O0 -g)
    add_link_options(--coverage)
  else()
    message(WARNING "ACTREE_COVERAGE: unsupported compiler ${CMAKE_CXX_COMPILER_ID}")
  endif()
endif()

# --- Vendored JSON parser (yyjson, MIT; see docs/external-libraries.md) ------
# Compiled into the library; its header is a private include (not part of the
# public API). The one warning-suppression keeps the vendored C file pristine.
set_source_files_properties(third_party/yyjson/yyjson.c PROPERTIES
  COMPILE_OPTIONS "-w")

# --- Actree library -------------------------------------------------
add_library(actree STATIC
  src/tree_node.cpp
  src/factory.cpp
  third_party/yyjson/yyjson.c
)
target_include_directories(actree PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
# ThreadedActionNode (header-inline) uses std::async and Blackboard a mutex, so
# every consumer needs the thread library; PUBLIC propagates it to them. Some
# Linux toolchains (glibc < 2.34) fail at run time without it.
find_package(Threads REQUIRED)
target_link_libraries(actree PUBLIC Threads::Threads)
target_include_directories(actree PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/yyjson)

# --- Examples -------------------------------------------------------
# Each example is a standalone app focused on one concept (see examples/
# README.md). file_runner is the generic "load a .json tree" runner, kept as
# actree_example for the trees/sample.json walkthrough; the rest build as
# actree_ex_<concept>.
add_executable(actree_example examples/file_runner.cpp)
target_link_libraries(actree_example PRIVATE actree)

foreach(ex
    sequence_fallback
    try_catch
    async_parallel
    reactive
    decorators
    time
    blackboard
    subtree
    multi_file
    programmatic
    instrumentation
    threaded
    ports)
  add_executable(actree_ex_${ex} examples/${ex}.cpp)
  target_link_libraries(actree_ex_${ex} PRIVATE actree)
endforeach()

# --- Tests (GoogleTest via FetchContent) ----------------------------
enable_testing()

include(FetchContent)
FetchContent_Declare(googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.15.2)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(actree_tests
  tests/test_control_nodes.cpp
  tests/test_decorator_nodes.cpp
  tests/test_leaf_nodes.cpp
  tests/test_blackboard.cpp
  tests/test_factory.cpp
  tests/test_subtree_scope.cpp
  tests/test_instrumentation.cpp
  tests/test_includes.cpp
)
target_link_libraries(actree_tests PRIVATE actree GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(actree_tests)
