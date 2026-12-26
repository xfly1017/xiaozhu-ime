# tests/CMakeLists.txt

set(FOCUS_UNIT_SOURCES
  test_main.cpp
  test_keymap.cpp
  test_dictionary.cpp
  test_viewmodel.cpp
  test_candidate_placement.cpp
  test_caret_anchor.cpp
  test_caret_positioning.cpp
  test_edit_session.cpp
)

add_executable(focus_tests ${FOCUS_UNIT_SOURCES})

target_include_directories(focus_tests PRIVATE
  ${CMAKE_SOURCE_DIR}/src
  ${CMAKE_SOURCE_DIR})

target_link_libraries(focus_tests PRIVATE focus_engine)

if(FOCUS_ENABLE_MATURE_CORE)
  add_executable(focus_mature_engine_tests test_mature_engine.cpp)
  target_link_libraries(focus_mature_engine_tests PRIVATE focus_engine)
  target_compile_definitions(focus_mature_engine_tests PRIVATE UNICODE _UNICODE)
endif()
add_executable(focus_mobile_engine_tests test_main.cpp test_mobile_engine.cpp)
target_include_directories(focus_mobile_engine_tests PRIVATE
  ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR})
target_link_libraries(focus_mobile_engine_tests PRIVATE
  focus_engine focus_input focus_common)
target_compile_definitions(focus_mobile_engine_tests PRIVATE UNICODE _UNICODE)
add_test(NAME mobile_engine COMMAND focus_mobile_engine_tests)

target_link_libraries(focus_tests
  PRIVATE focus_common focus_config focus_dictionary focus_ui focus_keymap
          focus_edit_session focus_caret)

if(MSVC)
  target_compile_definitions(focus_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()

add_test(NAME unit COMMAND focus_tests)

if(FOCUS_BUILD_TSF)
  add_executable(focus_tsf_com_tests test_tsf_com.cpp)
  target_include_directories(focus_tsf_com_tests PRIVATE ${CMAKE_SOURCE_DIR}/src)
  target_link_libraries(focus_tsf_com_tests PRIVATE ole32 uuid)
  target_compile_definitions(focus_tsf_com_tests PRIVATE FOCUS_USE_MOBILE_CORE=1)
  add_dependencies(focus_tsf_com_tests focus_tsf)
  add_test(NAME tsf_com COMMAND focus_tsf_com_tests)
endif()
