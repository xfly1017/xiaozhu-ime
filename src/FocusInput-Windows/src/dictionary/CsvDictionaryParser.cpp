// dictionary/CsvDictionaryParser.cpp
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "dictionary/CsvDictionaryParser.h"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace focus {

const char* DictTierName(DictTier tier) {
  switch (tier) {
    case DictTier::kBase:    return "base";
    case DictTier::kDomain:  return "domain";
    case DictTier::kPrivate: return "private";
  }
  return "base";
}

size_t DictionaryPack::Validate() const {
  size_t bad = 0;
  for (const auto& e : entries_) {
    if (!e.valid()) ++bad;
  }
  return bad;
}

std::string CsvDictionaryParser::StripBom(std::string s) {
  if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF &&
      static_cast<unsigned char>(s[1]) == 0xBB &&
      static_cast<unsigned char>(s[2]) == 0xBF) {
    s.erase(0, 3);
  }
  return s;
}

int64_t CsvDictionaryParser::ParseWeight(const std::string& s) {
  if (s.empty()) return 0;
  int64_t v = 0;
  size_t i = 0;
  bool neg = false;
  if (s[0] == '-') { neg = true; i = 1; }
  if (i >= s.size()) return 0;
  for (; i < s.size(); ++i) {
    if (!std::isdigit(static_cast<unsigned char>(s[i]))) return 0;
    v = v * 10 + (s[i] - '0');
  }
  if (neg) return 0;  // 负权重无意义，按 0 处理
  return v;
}

Result<void> CsvDictionaryParser::Parse(const std::string& content,
                                        const std::string& source_id,
                                        DictTier tier, DictionaryPack* out) {
  if (out == nullptr) {
    return Result<void>::Fail(ErrorCode::kInvalidArgument, "out 为空");
  }

  const std::string text = StripBom(content);
  std::istringstream in(text);
  std::string line;
  size_t line_no = 0;
  size_t skipped = 0;
  bool seen_data_row = false;  // 表头只可能是首个数据候选行

  while (std::getline(in, line)) {
    ++line_no;
    // 去掉 CR（CRLF 文件）
    if (!line.empty() && line.back() == '\r') line.pop_back();

    // 空行与注释行
    const auto first = line.find_first_not_of(" \t");
    if (first == std::string::npos) continue;
    if (line[first] == '#' || (line[first] == '/' && first + 1 < line.size() &&
                              line[first + 1] == '/')) {
      continue;
    }

    // 分隔符：优先 TSV，否则 CSV
    std::vector<std::string> fields;
    if (line.find('\t') != std::string::npos) {
      std::stringstream ss(line);
      std::string f;
      while (std::getline(ss, f, '\t')) fields.push_back(f);
    } else {
      std::stringstream ss(line);
      std::string f;
      while (std::getline(ss, f, ',')) fields.push_back(f);
    }

    // 表头检测：首个**数据候选行**（注释/空行不计入）且含 word/词/pinyin 关键字。
    // 不能用 line_no==1 —— 前面若有空行或注释，表头就会被当数据解析。
    if (!seen_data_row && fields.size() >= 2) {
      std::string h0, h1;
      for (char c : fields[0]) h0.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
      for (char c : fields[1]) h1.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
      if (h0.find("word") != std::string::npos ||
          h0.find("词") != std::string::npos ||
          h1.find("pinyin") != std::string::npos ||
          h1.find("拼音") != std::string::npos) {
        continue;  // 跳过表头
      }
    }
    seen_data_row = true;

    if (fields.size() < 2) { ++skipped; continue; }

    DictionaryEntry e;
    e.word = fields[0];
    e.pinyin = fields[1];
    if (e.word.empty() || e.pinyin.empty()) { ++skipped; continue; }
    if (fields.size() >= 3) {
      e.weight = ParseWeight(fields[2]);
    }
    e.tier = tier;
    e.source = source_id;
    out->Add(std::move(e));
  }

  if (out->empty()) {
    return Result<void>::Fail(ErrorCode::kInvalidArgument,
                              "词库未解析出任何有效词条");
  }
  return Result<void>::Ok();
}

}  // namespace focus