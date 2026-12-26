# ui/CMakeLists.txt — 候选窗视图模型 + 原生窗口
#
# 分层（任务书 G3-A2 §2）：
#   CandidateListViewModel  纯逻辑，**不依赖 windows.h、不依赖 librime**
#                          → 可在无 GUI 环境完整单测
#   CandidatePresenter      引擎 ⇄ ViewModel 的桥，不依赖 TSF
#   CandidateWindow         Win32 自绘，只消费 ViewModel
#
# 依赖方向严格单向：Window ← Presenter ← engine
# 未来接 TSF 时只需在更上层加适配，不动本目录。

add_library(focus_ui STATIC
  CandidateListViewModel.cpp
  CandidatePresenter.cpp
  CandidateWindow.cpp
)

target_include_directories(focus_ui PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(focus_ui
  PUBLIC focus_common focus_engine focus_input
  PRIVATE user32 gdi32 comctl32
)

if(MSVC)
  target_compile_definitions(focus_ui PRIVATE
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()

message(STATUS "focus_ui          : 候选窗视图模型 + 原生窗口")
