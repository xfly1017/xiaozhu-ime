# tsf/CMakeLists.txt — TSF 前端
#
# ⚠️ focus_tsf 构建 DLL，但**不执行任何注册**。
#    注册需用户明确许可后在 G2 阶段单独执行。

# ---------------------------------------------------------------------------
# 1) 按键映射（纯逻辑，无 Win32 依赖）
#    独立成库以便单元测试直接链接，不需要拉起整个 TSF DLL。
#    必须在使用它的 target 之前定义。
# ---------------------------------------------------------------------------
add_library(focus_keymap STATIC
  FocusKeyMap.cpp
)
target_include_directories(focus_keymap PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(focus_keymap PUBLIC focus_common kernel32)
if(MSVC)
  target_compile_definitions(focus_keymap PRIVATE
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()

# ---------------------------------------------------------------------------
# 1b) 编辑会话：所有权模型 + 状态版本守卫
#     同样独立成库 —— 测试要能注入假宿主验证"同步被拒/异步受理/永不执行"
#     三条路径，不能为了跑这个测试去拉起整个 TSF DLL。
# ---------------------------------------------------------------------------
add_library(focus_edit_session STATIC
  FocusEditSession.cpp
)
target_include_directories(focus_edit_session PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(focus_edit_session PUBLIC focus_common)
if(MSVC)
  target_compile_definitions(focus_edit_session PRIVATE
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()

# ---------------------------------------------------------------------------
# 1c) 候选窗锚点解析：探测 → 分类 → 决策 → 回退
#     和 1b 同样的理由：这段逻辑原来整个长在 PositionCandidateWindow 里，
#     只能靠"装进真实宿主打字"验证。抽成库之后可以用假 ITfContext /
#     ITfContextView 完整驱动（tests/test_caret_positioning.cpp，即 L1）。
# ---------------------------------------------------------------------------
add_library(focus_caret STATIC
  CaretPositioner.cpp
)
target_include_directories(focus_caret PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(focus_caret PUBLIC focus_common focus_edit_session)
if(MSVC)
  target_compile_definitions(focus_caret PRIVATE
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()

# ---------------------------------------------------------------------------
# 2) TSF 前端 DLL
# ---------------------------------------------------------------------------
add_library(focus_tsf SHARED
  FocusComServer.def
  FocusComServer.cpp
  FocusLangBar.cpp
  FocusMenu.cpp
  FocusProbe.cpp
  FocusTextInputProcessor.cpp
)

target_include_directories(focus_tsf PUBLIC ${CMAKE_SOURCE_DIR}/src)
if(FOCUS_ENABLE_MATURE_CORE)
  target_compile_definitions(focus_tsf PRIVATE FOCUS_ENABLE_MATURE_CORE=1)
  if(FOCUS_ARCH STREQUAL "x86")
    set(_mature_stage "${CMAKE_SOURCE_DIR}/build-mature-adapter/stage-x86")
  else()
    set(_mature_stage "${CMAKE_SOURCE_DIR}/build-mature-adapter/stage")
  endif()
  if(NOT EXISTS "${_mature_stage}/runtime/libmature_session_bridge.dll")
    message(FATAL_ERROR "Missing ${FOCUS_ARCH} mature runtime; run stage_mature_runtime.py for that architecture")
  endif()
  add_custom_command(TARGET focus_tsf POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${_mature_stage}/runtime" "$<TARGET_FILE_DIR:focus_tsf>/resources/share/mature/runtime"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${_mature_stage}/assets" "$<TARGET_FILE_DIR:focus_tsf>/resources/share/mature/assets")
endif()
target_link_libraries(focus_tsf
  PUBLIC focus_common focus_config focus_engine focus_keymap focus_ui
         focus_edit_session focus_caret
  PRIVATE user32 gdi32 msimg32 ole32 oleaut32 uuid advapi32 shell32
)

set_target_properties(focus_tsf PROPERTIES
  OUTPUT_NAME "focus_tsf"
  PREFIX ""                 # 去掉 lib 前缀，产出 focus_tsf.dll
)

# 方案或词典变化也必须重新执行 POST_BUILD 拷贝；仅依赖 C++ 链接会留下旧资源。
set_property(TARGET focus_tsf APPEND PROPERTY LINK_DEPENDS
  "${CMAKE_SOURCE_DIR}/resources/dictionary/focus_aosp.dict.yaml"
  "${CMAKE_SOURCE_DIR}/resources/dictionary/focus_general.dict.yaml"
  "${CMAKE_SOURCE_DIR}/resources/dictionary/focus_shared.dict.yaml"
  "${CMAKE_SOURCE_DIR}/resources/dictionary/context-trigrams.tsv"
  "${CMAKE_SOURCE_DIR}/resources/dictionary/word-model.bin"
)


add_custom_command(TARGET focus_tsf POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "$<TARGET_FILE_DIR:focus_tsf>/resources/share"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/resources/dictionary/focus_aosp.dict.yaml"
          "$<TARGET_FILE_DIR:focus_tsf>/resources/share/focus_aosp.dict.yaml"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/resources/dictionary/focus_general.dict.yaml"
          "$<TARGET_FILE_DIR:focus_tsf>/resources/share/focus_general.dict.yaml"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/resources/dictionary/focus_shared.dict.yaml"
          "$<TARGET_FILE_DIR:focus_tsf>/resources/share/focus_shared.dict.yaml"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/resources/dictionary/context-trigrams.tsv"
          "$<TARGET_FILE_DIR:focus_tsf>/resources/share/context-trigrams.tsv"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/resources/dictionary/word-model.bin"
          "$<TARGET_FILE_DIR:focus_tsf>/resources/share/word-model.bin"
  # 语言档案的 IconFile 指向这个 .ico（系统输入指示器画的就是它，
  # 没有它系统只能退回去画「简体」）。必须和 DLL 同目录部署。
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/resources/icons/focus.ico"
          "$<TARGET_FILE_DIR:focus_tsf>/focus.ico"
  COMMENT "Pack dictionaries + input indicator icon beside focus_tsf.dll"
)


if(MSVC)
  target_compile_definitions(focus_tsf PRIVATE
    _CRT_SECURE_NO_WARNINGS
    UNICODE
    _UNICODE
  )
  target_compile_options(focus_tsf PRIVATE /wd4996)
endif()

# ---------------------------------------------------------------------------
# 3) 注册工具：只编译，不自动执行
# ---------------------------------------------------------------------------
add_executable(focus-register
  ${CMAKE_SOURCE_DIR}/tools/focus-register/focus_register.cpp
)
target_include_directories(focus-register PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(focus-register
  PRIVATE focus_common user32 ole32 oleaut32 uuid advapi32 shell32
)
if(MSVC)
  target_compile_definitions(focus-register PRIVATE
    UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
endif()

message(STATUS "TSF 注册工具已构建（未执行注册，需用户许可）")
