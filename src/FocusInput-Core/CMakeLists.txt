cmake_minimum_required(VERSION 3.20)
project(FocusInputCore LANGUAGES CXX)
if(MSVC)
  add_compile_options(/utf-8)
endif()

add_library(focus_input_core STATIC
  src/focus_core.cpp
  src/focus_core_c.cpp
  src/word_language_model.cpp
  src/typo_learning.cpp
)
target_include_directories(focus_input_core PUBLIC include)
target_compile_features(focus_input_core PUBLIC cxx_std_17)

if(WIN32)
  add_executable(focus_core_merge tools/merge_learning.cpp)
  target_link_libraries(focus_core_merge PRIVATE focus_input_core)
endif()

option(FOCUS_CORE_BUILD_TESTS "Build portable core tests" ON)
if(FOCUS_CORE_BUILD_TESTS)
  enable_testing()
  add_executable(focus_core_tests tests/focus_core_tests.cpp)
  target_link_libraries(focus_core_tests PRIVATE focus_input_core)
  add_test(NAME focus_core_tests COMMAND focus_core_tests)
  add_executable(focus_core_probe tests/focus_core_probe.cpp)
  target_link_libraries(focus_core_probe PRIVATE focus_input_core)
endif()
