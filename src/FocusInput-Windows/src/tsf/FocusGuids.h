// tsf/FocusGuids.h — COM GUID 与注册标识
//
// ⚠️ 本文件定义 GUID 但**不执行任何注册动作**。
//    注册需写注册表并调用 ITfInputProcessorProfileMgr，属系统级变更，
//    必须在获得用户明确许可后由 tools/focus-register 执行（G2 门禁）。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_TSF_FOCUS_GUIDS_H_
#define FOCUS_TSF_FOCUS_GUIDS_H_

#include <guiddef.h>

namespace focus {

// ---- 需与注册脚本保持一致的标识 ----
// 修改任一项都必须同步更新 tools/focus-register/ 与注册文档，
// 否则会出现「注册了但系统找不到」或「卸载不干净」。

// COM 类：Text Input Processor
#ifdef FOCUS_MATURE_TEST_IDENTITY
constexpr GUID kClsidTip = {
    0xf57559a7, 0x4565, 0x4e70,
    {0x8a, 0x30, 0x48, 0x50, 0x2f, 0xdb, 0xfc, 0xb8}};
constexpr GUID kProfileFocusZh = {
    0xb8ececfc, 0x8365, 0x4cf5,
    {0xba, 0xb1, 0xd3, 0xc2, 0xad, 0x55, 0x29, 0x0b}};
constexpr GUID kProfileFocusEn = {
    0x493a78e2, 0xf759, 0x4c70,
    {0x90, 0x57, 0x9f, 0x32, 0xc6, 0xdd, 0x8f, 0x92}};
#else
constexpr GUID kClsidTip = {
    0x7f3a1c42, 0x9b5e, 0x4d18,
    {0x9a, 0x2f, 0x6c, 0x8d, 0x1e, 0x4b, 0x77, 0x35}};

// 语言档案（Language Profile）
constexpr GUID kProfileFocusZh = {
    0x2b6d9e18, 0x4f3c, 0x4a92,
    {0xbe, 0x71, 0x05, 0xd8, 0x3a, 0x96, 0x22, 0xc4}};

constexpr GUID kProfileFocusEn = {
    0x5c8a3f27, 0x71b4, 0x4d0e,
    {0xa9, 0x36, 0x2b, 0x81, 0x47, 0xde, 0x59, 0x0a}};
#endif

// TSF 专用类别 ID（Windows 定义，勿改）
constexpr GUID kGUID_TSUI_CLSID = {
    0xea1a7012, 0x2261, 0x11d3,
    {0x95, 0xea, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xec}};

constexpr GUID kGUID_TUI_Interface = {
    0x1c08875a, 0x2261, 0x11d3,
    {0x95, 0xea, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xec}};

constexpr GUID kGUID_TF_IAService = {
    0xcf286248, 0x2261, 0x11d3,
    {0x95, 0xea, 0x00, 0xa0, 0xc9, 0x22, 0xe6, 0xec}};

// 显示名称（注册表与语言列表中展示）
#ifdef FOCUS_MATURE_TEST_IDENTITY
constexpr wchar_t kDisplayNameZh[] = L"专注输入法（成熟内核测试）";
#else
constexpr wchar_t kDisplayNameZh[] = L"专注输入法";
#endif
constexpr wchar_t kDisplayNameEn[] = L"Focus Input (English)";
constexpr wchar_t kLanguageZh[] = L"zh-CN";
constexpr wchar_t kLanguageEn[] = L"en-US";
constexpr wchar_t kIconFile[] = L"focus.ico";

}  // namespace focus

#endif  // FOCUS_TSF_FOCUS_GUIDS_H_
