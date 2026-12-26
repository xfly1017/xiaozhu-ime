# tools/CMakeLists.txt — 诊断与注册工具
#
# ⚠️ focus-register 会写注册表，本阶段**只编译不执行**（需用户许可）。

if(TARGET focus_engine)
  add_executable(focus_tsf_engine_probe
    ${CMAKE_CURRENT_SOURCE_DIR}/tsf-engine-probe/probe.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/tsf-engine-probe/regress.cpp
  )
  target_include_directories(focus_tsf_engine_probe PRIVATE ${CMAKE_SOURCE_DIR}/src)
  target_link_libraries(focus_tsf_engine_probe
    PRIVATE focus_engine)
  if(MSVC)
    target_compile_definitions(focus_tsf_engine_probe PRIVATE
      _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
  endif()
endif()



# ---------------------------------------------------------------------------
# focus_ime_demo：独立 GUI 测试宿主（G3-A2）
#
# ⚠️ 它是**普通 Win32 窗口**，不注册任何 TSF 组件、不写注册表。
#    用途：验证真实候选窗的显示 / 键盘 / 鼠标 / 翻页 / 焦点交互。
# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# focus_tsf_host_test：真实 TSF 宿主端到端测试（G4-a）
#
# ⚠️ 会短暂抢占前台焦点：TSF 只处理前台线程的按键。
#    窗口约 2 秒后自动关闭，不写注册表、不注册任何组件。
#    覆盖：拼音进文档 / 候选窗出现 / 空格上屏 / 删空 / 删空后继续输入 /
#          Esc 取消 / 取消后继续输入。
# ---------------------------------------------------------------------------
add_executable(focus_tsf_host_test
  ${CMAKE_CURRENT_SOURCE_DIR}/tsf-host-test/host_test.cpp
)
target_include_directories(focus_tsf_host_test PRIVATE ${CMAKE_SOURCE_DIR}/src)
if(FOCUS_ENABLE_MATURE_CORE)
  target_compile_definitions(focus_tsf_host_test PRIVATE FOCUS_ENABLE_MATURE_CORE=1)
endif()
# msctf.lib 不在 SDK 里（TSF 的 IID/CLSID 都在 uuid.lib，接口是纯虚表无需导入库）
target_link_libraries(focus_tsf_host_test PRIVATE user32 ole32 oleaut32 uuid)
if(MSVC)
  target_compile_definitions(focus_tsf_host_test PRIVATE
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
  target_compile_options(focus_tsf_host_test PRIVATE /wd4996 /utf-8)
endif()
message(STATUS "focus_tsf_host_test : 已构建（真实 TSF 宿主端到端测试）")

add_executable(focus_manual_ime_host WIN32
  ${CMAKE_CURRENT_SOURCE_DIR}/manual-ime-host/main.cpp)
target_link_libraries(focus_manual_ime_host PRIVATE user32)
target_compile_definitions(focus_manual_ime_host PRIVATE UNICODE _UNICODE)

add_executable(focus_knowledge_crypto ${CMAKE_CURRENT_SOURCE_DIR}/knowledge_crypto.cpp)
target_link_libraries(focus_knowledge_crypto PRIVATE bcrypt)

# ---------------------------------------------------------------------------
# keyaudit：键码映射审查探针（G3-A2-H 任务一）
#
# ⚠️ 它只**查询** Windows 的 VK/扫描码事实（MapVirtualKey 等），
#    不模拟按键、不注入输入、不注册任何组件。
#    用于人工核对 InputKey.cpp 的硬编码区间是否与 Win32 一致。
# ---------------------------------------------------------------------------
add_executable(keyaudit ${CMAKE_CURRENT_SOURCE_DIR}/keyaudit/keyaudit.cpp)
target_link_libraries(keyaudit PRIVATE user32)
if(MSVC)
  target_compile_definitions(keyaudit PRIVATE
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
  # C4819: 源文件含中文注释，需以 UTF-8 读取
  target_compile_options(keyaudit PRIVATE /wd4996 /utf-8)
endif()
message(STATUS "keyaudit         : 已构建（键码映射审查探针）")
