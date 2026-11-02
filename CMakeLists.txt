cmake_minimum_required(VERSION 3.16)
project(actree VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(GNUInstallDirs)

# True when actree is the top-level project, false under add_subdirectory /
# FetchContent (PROJECT_IS_TOP_LEVEL needs CMake 3.21; this works on 3.16).
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(ACTREE_TOP_LEVEL ON)
else()
  set(ACTREE_TOP_LEVEL OFF)
endif()

# Examples and tests build by default only for actree's own checkout, so a
# consuming project builds just the library (and does not fetch GoogleTest).
option(ACTREE_BUILD_EXAMPLES "Build the example apps" ${ACTREE_TOP_LEVEL})
option(ACTREE_BUILD_TESTS "Build the tests (fetches GoogleTest)" ${ACTREE_TOP_LEVEL})
# Treat warnings as errors in actree's own targets only (not in fetched
# dependencies such as GoogleTest). CI turns this on.
option(ACTREE_WERROR "Treat warnings as errors in actree's targets" OFF)
# Install rules and the CMake package (find_package(actree)) for this checkout;
# off under add_subdirectory so a consumer's install does not pick up actree.
option(ACTREE_INSTALL "Generate the install target" ${ACTREE_TOP_LEVEL})

if(ACTREE_TOP_LEVEL AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

if(MSVC)
  # /permissive- for standard conformance; /utf-8 so the source charset does
  # not depend on the build machine's code page.
  add_compile_options(/W4 /permissive- /utf-8)
  set(ACTREE_WERROR_FLAG /WX)
else()
  add_compile_options(-Wall -Wextra)
  set(ACTREE_WERROR_FLAG -Werror)
endif()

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
if(MSVC)
  set(ACTREE_NO_WARNINGS_FLAG /w)
else()
  set(ACTREE_NO_WARNINGS_FLAG -w)
endif()
set_source_files_properties(third_party/yyjson/yyjson.c PROPERTIES
  COMPILE_OPTIONS "${ACTREE_NO_WARNINGS_FLAG}")

# --- Actree library -------------------------------------------------
add_library(actree STATIC
  src/tree_node.cpp
  src/factory.cpp
  src/protocol.cpp
  third_party/yyjson/yyjson.c
)
# Consumers use the namespaced name, the same under add_subdirectory and
# find_package.
add_library(actree::actree ALIAS actree)
target_include_directories(actree PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
# Consumers compile actree's headers, so they need C++17 too.
target_compile_features(actree PUBLIC cxx_std_17)
if(ACTREE_WERROR)
  target_compile_options(actree PRIVATE ${ACTREE_WERROR_FLAG})
endif()
# ThreadedActionNode (header-inline) uses std::async and Blackboard a mutex, so
# every consumer needs the thread library; PUBLIC propagates it to them. Some
# Linux toolchains (glibc < 2.34) fail to link without it.
find_package(Threads REQUIRED)
target_link_libraries(actree PUBLIC Threads::Threads)
target_include_directories(actree PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/yyjson)

# --- Install and CMake package --------------------------------------
# `cmake --install` puts the static library, the public headers, and an
# actreeConfig.cmake package, so a consumer can find_package(actree) and link
# actree::actree. yyjson is compiled into the library and not installed.
if(ACTREE_INSTALL)
  include(CMakePackageConfigHelpers)
  install(TARGETS actree EXPORT actreeTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(DIRECTORY include/actree DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(EXPORT actreeTargets
    NAMESPACE actree::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/actree)
  configure_package_config_file(cmake/actreeConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/actreeConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/actree)
  # 0.x: a minor release may break the API, so only the same minor matches.
  write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/actreeConfigVersion.cmake
    COMPATIBILITY SameMinorVersion)
  install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/actreeConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/actreeConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/actree)
endif()

# --- Examples -------------------------------------------------------
# Each example is a standalone app focused on one concept (see examples/
# README.md). file_runner is the generic "load a .json tree" runner, kept as
# actree_example for the trees/sample.json walkthrough; the rest build as
# actree_ex_<concept>.
if(ACTREE_BUILD_EXAMPLES)
  add_executable(actree_example examples/file_runner.cpp)
  target_link_libraries(actree_example PRIVATE actree)

  set(ACTREE_EXAMPLES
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
      ports
      clock
      monitor_log)
  foreach(ex IN LISTS ACTREE_EXAMPLES)
    add_executable(actree_ex_${ex} examples/${ex}.cpp)
    target_link_libraries(actree_ex_${ex} PRIVATE actree)
  endforeach()
  if(ACTREE_WERROR)
    target_compile_options(actree_example PRIVATE ${ACTREE_WERROR_FLAG})
    foreach(ex IN LISTS ACTREE_EXAMPLES)
      target_compile_options(actree_ex_${ex} PRIVATE ${ACTREE_WERROR_FLAG})
    endforeach()
  endif()
endif()

# --- Tests (GoogleTest via FetchContent) ----------------------------
if(ACTREE_BUILD_TESTS)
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
    tests/test_time.cpp
    tests/test_structure.cpp
    tests/test_protocol.cpp
  )
  target_link_libraries(actree_tests PRIVATE actree GTest::gtest_main)
  # The protocol tests parse the producer's JSON lines with the vendored yyjson
  # (compiled into the library).
  target_include_directories(actree_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/yyjson)
  if(ACTREE_WERROR)
    target_compile_options(actree_tests PRIVATE ${ACTREE_WERROR_FLAG})
  endif()

  include(GoogleTest)
  gtest_discover_tests(actree_tests)
endif()
