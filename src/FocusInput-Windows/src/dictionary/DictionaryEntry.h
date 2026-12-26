// dictionary/DictionaryEntry.h — 统一词条模型
//
// 这是跨平台词库的**唯一权威格式**（docs/ANDROID_INTEGRATION.md §4）：
// CSV/TSV 是人工维护的权威源，本结构是内存表示，各端各自编译为本引擎格式。
// Android 端与 Windows 端共享同一批 CSV/TSV，但不共享编译产物。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_DICTIONARY_DICTIONARY_ENTRY_H_
#define FOCUS_DICTIONARY_DICTIONARY_ENTRY_H_

#include <cstdint>
#include <string>
#include <vector>

namespace focus {

// 词库分层（任务书 §8.2）。
enum class DictTier : int {
  kBase = 0,    // 基础词库：随安装包，Apache-2.0 AOSP 派生
  kDomain = 1,  // 专业词库：古琴/医学/法律，独立数据包，可启停
  kPrivate = 2, // 私人词库：用户姓名/术语，永不被更新覆盖
};

const char* DictTierName(DictTier tier);

// 单条词条。
struct DictionaryEntry {
  std::string word;      // 词条，如「梅花三弄」
  std::string pinyin;    // 带声调或不带均可，如「mei hua san nong」
  int64_t weight = 0;    // 词频；来源词库未提供时为 0
  DictTier tier = DictTier::kBase;
  std::string source;    // 来源标识，如 aosp / guqin / user

  bool valid() const { return !word.empty() && !pinyin.empty(); }
};

// 词库包：一组同 tier 的词条。
class DictionaryPack {
 public:
  DictionaryPack() = default;
  explicit DictionaryPack(std::string name) : name_(std::move(name)) {}

  const std::string& name() const { return name_; }
  void set_name(std::string n) { name_ = std::move(n); }

  DictTier tier() const { return tier_; }
  void set_tier(DictTier t) { tier_ = t; }

  const std::vector<DictionaryEntry>& entries() const { return entries_; }
  void Add(DictionaryEntry e) { entries_.push_back(std::move(e)); }
  size_t size() const { return entries_.size(); }
  bool empty() const { return entries_.empty(); }

  // 校验词条合法性，返回无效条目数。
  size_t Validate() const;

 private:
  std::string name_;
  DictTier tier_ = DictTier::kBase;
  std::vector<DictionaryEntry> entries_;
};

}  // namespace focus

#endif  // FOCUS_DICTIONARY_DICTIONARY_ENTRY_H_