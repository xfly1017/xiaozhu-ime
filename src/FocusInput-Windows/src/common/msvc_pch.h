// common/msvc_pch.h — MSVC /MT 必需的强制预包含头
//
// ⚠️ 为什么要这个文件（实测踩坑记录）：
//
//   本工程统一用 **/MT**（静态 CRT），因为 librime 的
//   cmake/cxx_flag_overrides.cmake 硬编码 /MT，其 5 个依赖库也必须一致，
//   否则链接报 LNK2005「already defined」+ LNK2019 __imp_xxx。
//
//   但 MSVC 19.44 在 /MT 模式下有个头文件顺序缺陷：
//     <yvals_core.h>（由 <windows.h>/<objbase.h> 间接引入）先于
//     <type_traits> 被解析，导致 xsmf_control.h:48 的
//     `conditional_t` 未定义 → 所有包含 <windows.h> 的 TU 编译失败。
//
//   症状（很容易误判为 librime 问题）：
//     xsmf_control.h(48): error C2061: 语法错误: 缺少标识符"conditional_t"
//     xsmf_control.h(53): error C2061: 语法错误: 缺少标识符"_SMF_control_copy"
//
//   实测验证：`<type_traits>` 放在 `<windows.h>` **之前**即可（0 error）。
//
// 用法：CMake 里对 MSVC 全局 add_compile_options(/FI common/msvc_pch.h)
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_COMMON_MSVC_PCH_H_
#define FOCUS_COMMON_MSVC_PCH_H_

#if defined(_MSC_VER)

// ⚠️ 必须最先包含，且在 windows.h 之前。
#include <type_traits>
#include <utility>

// MSVC 的静态 CRT 模式下还会因 _ITERATOR_DEBUG_LEVEL 相关宏顺序问题
// 在 <vector>/<string> 上出问题，故一并前置。
#include <cstddef>
#include <cstdint>

#endif  // _MSC_VER

#endif  // FOCUS_COMMON_MSVC_PCH_H_