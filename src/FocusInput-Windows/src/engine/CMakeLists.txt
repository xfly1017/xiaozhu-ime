# engine/CMakeLists.txt — 引擎封装层

# 默认仍编译 libime 适配。FOCUS_ENABLE_RIME_SESSION 打开后才把
# Core tools/rime_session 链进 TSF。当前没有可用的 Android/Windows 产品包，
# 因此默认保持关闭，避免试验代码覆盖现役输入法。
option(FOCUS_ENABLE_RIME_SESSION "Link the isolated librime session into TSF" OFF)

set(FOCUS_ENGINE_ADAPTER MobileEngineAdapter.cpp)
if(FOCUS_ENABLE_RIME_SESSION)
  set(FOCUS_ENGINE_ADAPTER RimeSessionAdapter.cpp)
endif()
add_library(focus_engine STATIC ${FOCUS_ENGINE_ADAPTER} MatureSession.cpp KeySymMap.cpp)

target_include_directories(focus_engine PUBLIC ${CMAKE_SOURCE_DIR}/src)
if(FOCUS_ENABLE_RIME_SESSION)
  target_sources(focus_engine PRIVATE
    ${CMAKE_SOURCE_DIR}/../FocusInput-Core/tools/rime_session/focus_rime_session.cpp)
  target_include_directories(focus_engine PRIVATE
    ${CMAKE_SOURCE_DIR}/../FocusInput-Core/tools/rime_session
    ${CMAKE_SOURCE_DIR}/../ZhuLife/.artifacts/rime-migration/upstream/librime/src)
endif()
target_link_libraries(focus_engine
  # focus_input 是唯一键码转换入口，必须 PUBLIC：
  #下游（ui / tests / tools）会经由EngineSession 用到 AnalyzeKey。
  PUBLIC focus_common focus_input
)
target_link_libraries(focus_engine PRIVATE focus_input_core)

if(MSVC)
  target_compile_definitions(focus_engine PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
