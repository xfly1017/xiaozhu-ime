# dictionary/CMakeLists.txt

add_library(focus_dictionary STATIC
  CsvDictionaryParser.cpp
)

target_include_directories(focus_dictionary PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(focus_dictionary PUBLIC focus_common)

if(MSVC)
  target_compile_definitions(focus_dictionary PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()