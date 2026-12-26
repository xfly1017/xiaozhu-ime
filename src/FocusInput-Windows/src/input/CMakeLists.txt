# input/CMakeLists.txt — 统一输入事件模型与键码转换
#
# ⚠️ 本库是**唯一**的键码转换入口（任务书 G3-A2 §1）。
#    src/tsf/FocusKeyMap 与 src/engine/KeySymMap 是历史遗留的
#    两张互相矛盾的表，G3-A2 已把引擎侧改为走本库。
#    FocusKeyMap 暂保留作为 KeyIntent 的对外语义定义（被 TSF 层引用），
#    但其内部实现已改为委托本库，保证两处不再有重复逻辑。

add_library(focus_input STATIC
  InputKey.cpp
)

target_include_directories(focus_input PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(focus_input PUBLIC focus_common)

if(MSVC)
  target_compile_definitions(focus_input PRIVATE
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()
