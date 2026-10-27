# A minimal downstream project. CI builds it two ways:
#
# - add_subdirectory (default): checks that a consumer gets only the library
#   (no examples, no GoogleTest).
# - installed package (-DCONSUMER_USE_PACKAGE=ON, with CMAKE_PREFIX_PATH set to
#   an actree install prefix): checks find_package(actree) and the exported
#   target.
#
# Both link the namespaced actree::actree and check that the library's usage
# requirements (include path, C++17, thread library) propagate to the consumer.
cmake_minimum_required(VERSION 3.16)
project(actree_consumer CXX)

option(CONSUMER_USE_PACKAGE "Use an installed actree via find_package" OFF)

if(CONSUMER_USE_PACKAGE)
  find_package(actree 0.1 REQUIRED CONFIG)
else()
  add_subdirectory(../.. actree)
endif()

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE actree::actree)
