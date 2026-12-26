cmake_minimum_required(VERSION 3.20)
project(ZhuImeSharedCore LANGUAGES CXX)

set(FOCUS_CORE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../FocusInput-Core")
if(NOT EXISTS "${FOCUS_CORE_ROOT}/include/focus_core_c.h")
  message(FATAL_ERROR "FocusInput-Core sibling checkout is required")
endif()
set(FOCUS_CORE_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory("${FOCUS_CORE_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/focus-core")

# Debug APKs are used on device; keep the candidate engine fast there too.
target_compile_options(focus_input_core PRIVATE -O2)

add_library(zhu_ime_core SHARED shared_input_core_jni.cpp)
target_link_libraries(zhu_ime_core PRIVATE focus_input_core)
target_compile_features(zhu_ime_core PRIVATE cxx_std_17)
target_compile_options(zhu_ime_core PRIVATE -O2)
