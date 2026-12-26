// dictionary/CsvDictionaryParser.h — CSV/TSV 词库导入
//
// 第一版支持的输入格式（任务书 §8.2）：
//   CSV: word,pinyin[,weight]
//   TSV: word\tpinyin[\tweight]
// 首行可以是表头（含 'word' 或 '词' 会被跳过）。
// UTF-8 输入；带 BOM 会被自动去除。
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#ifndef FOCUS_DICTIONARY_CSV_DICTIONARY_PARSER_H_
#define FOCUS_DICTIONARY_CSV_DICTIONARY_PARSER_H_

#include <string>

#include "common/Result.h"
#include "dictionary/DictionaryEntry.h"

namespace focus {

class CsvDictionaryParser {
 public:
  // content  : 文件全文（UTF-8，可含 BOM）
  // source_id: 来源标识，写入每条词条的 source 字段
  // tier     : 该文件所属层级
  // out      : 解析结果
  static Result<void> Parse(const std::string& content,
                            const std::string& source_id, DictTier tier,
                            DictionaryPack* out);

  // 去除 UTF-8 BOM。
  static std::string StripBom(std::string s);

  // 解析单个权重字段；非整数或负数返回 0。
  static int64_t ParseWeight(const std::string& s);
};

}  // namespace focus

#endif  // FOCUS_DICTIONARY_CSV_DICTIONARY_PARSER_H_