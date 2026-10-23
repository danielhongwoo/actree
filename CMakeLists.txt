cmake_minimum_required(VERSION 3.16)
project(actree CXX)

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

# --- Actree library -------------------------------------------------
add_library(actree STATIC
  src/tree_node.cpp
  src/json.cpp
  src/factory.cpp
)
target_include_directories(actree PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)

# --- Example --------------------------------------------------------
add_executable(actree_example examples/main.cpp)
target_link_libraries(actree_example PRIVATE actree)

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
)
target_link_libraries(actree_tests PRIVATE actree GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(actree_tests)
