# config/CMakeLists.txt

add_library(focus_config STATIC
  AppPaths.cpp
)

target_include_directories(focus_config PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(focus_config
  PUBLIC focus_common
  PRIVATE ole32 shell32
)

if(MSVC)
  target_compile_definitions(focus_config PRIVATE
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()