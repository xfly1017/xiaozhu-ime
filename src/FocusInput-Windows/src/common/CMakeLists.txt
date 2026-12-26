# common/CMakeLists.txt

add_library(focus_common STATIC
  Logger.cpp
)

target_include_directories(focus_common PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(focus_common PUBLIC kernel32)

if(MSVC)
  target_compile_definitions(focus_common PRIVATE
    _CRT_SECURE_NO_WARNINGS
    UNICODE
    _UNICODE
  )
endif()