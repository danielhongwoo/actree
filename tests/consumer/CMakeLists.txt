# A minimal downstream project that pulls actree in with add_subdirectory. CI
# builds it to check that a consumer gets only the library (no examples, no
# GoogleTest) and that the library's usage requirements (include path, C++17,
# thread library) propagate through `target_link_libraries`.
cmake_minimum_required(VERSION 3.16)
project(actree_consumer CXX)

add_subdirectory(../.. actree)

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE actree)
