// tests/test_dictionary.cpp — 词库解析与候选列表测试
//
// 许可证：本文件为专注输入法自有版权，可闭源商业分发。

#include "tests/test_framework.h"

#include "dictionary/CsvDictionaryParser.h"
#include "engine/CandidateList.h"

using namespace focus;

TEST(CandidateList, EmptyAndPopulate) {
  CandidateList list;
  EXPECT_TRUE(list.empty());
  EXPECT_EQ(list.page_count(), 0u);

  std::vector<Candidate> items;
  items.push_back({L"你好", L"", 1});
  items.push_back({L"尼豪", L"", 2});
  items.push_back({L"泥沼", L"", 3});
  list.SetPage(std::move(items), 0, 3, 3);

  EXPECT_FALSE(list.empty());
  EXPECT_EQ(list.size(), 3u);
  EXPECT_EQ(list.page_count(), 1u);
  EXPECT_FALSE(list.has_next_page());
}

TEST(CandidateList, Paging) {
  CandidateList list;
  std::vector<Candidate> page1;
  page1.push_back({L"你", L"", 1});
  page1.push_back({L"泥", L"", 2});
  list.SetPage(std::move(page1), 0, 2, 5);

  // 5 条 / 每页 2 条 = 3 页；当前第 0 页 → 有下一页、无上一页
  EXPECT_EQ(list.page_count(), 3u);
  EXPECT_TRUE(list.has_next_page());
  EXPECT_FALSE(list.has_prev_page());

  std::vector<Candidate> page2;
  page2.push_back({L"尼", L"", 1});
  list.SetPage(std::move(page2), 1, 2, 5);
  EXPECT_TRUE(list.has_next_page());   // 第 1 页 → 还有第 2 页
  EXPECT_TRUE(list.has_prev_page());

  // 跳到最后一页（page=2）：此时才没有下一页
  std::vector<Candidate> page3;
  page3.push_back({L"妮", L"", 1});
  list.SetPage(std::move(page3), 2, 2, 5);
  EXPECT_FALSE(list.has_next_page());
  EXPECT_TRUE(list.has_prev_page());
}

TEST(CandidateList, LookupByIndex) {
  CandidateList list;
  std::vector<Candidate> items;
  items.push_back({L"你好", L"", 1});
  items.push_back({L"尼豪", L"", 2});
  list.SetPage(std::move(items), 0, 5, 5);

  const Candidate* c = list.ByDisplayIndex(2);
  EXPECT_TRUE(c != nullptr);
  if (c != nullptr) {
    EXPECT_TRUE(c->text == L"尼豪");
  }
  EXPECT_TRUE(list.ByDisplayIndex(9) == nullptr);
  EXPECT_TRUE(list.ByDisplayIndex(0) == nullptr);
}

TEST(CsvParser, BasicCsv) {
  const std::string csv = "word,pinyin,weight\n"
                          "你好,ni hao,100\n"
                          "中国,zhong guo,90\n";
  DictionaryPack pack("test");
  auto r = CsvDictionaryParser::Parse(csv, "unit-test", DictTier::kBase, &pack);
  EXPECT_TRUE(r.ok());
  EXPECT_EQ(pack.size(), 2u);
  if (pack.size() == 2) {
    EXPECT_TRUE(pack.entries()[0].word == "你好");
    EXPECT_TRUE(pack.entries()[0].pinyin == "ni hao");
    EXPECT_EQ(pack.entries()[0].weight, 100);
    EXPECT_EQ(pack.Validate(), 0u);
  }
}

TEST(CsvParser, TsvFormat) {
  const std::string tsv = "梅花三弄\tmei hua san nong\t50\n"
                          "广陵散\tguang ling san\t40\n";
  DictionaryPack pack("guqin");
  auto r = CsvDictionaryParser::Parse(tsv, "guqin", DictTier::kDomain, &pack);
  EXPECT_TRUE(r.ok());
  EXPECT_EQ(pack.size(), 2u);
}

TEST(CsvParser, SkipsCommentsAndEmptyLines) {
  const std::string content = "# 注释行\n"
                              "\n"
                              "// 另一种注释\n"
                              "词,拼音\n"
                              "泛音,fan yin\n";
  DictionaryPack pack;
  auto r = CsvDictionaryParser::Parse(content, "t", DictTier::kDomain, &pack);
  EXPECT_TRUE(r.ok());
  EXPECT_EQ(pack.size(), 1u);
}

TEST(CsvParser, ChineseHeader) {
  const std::string csv = "词条,拼音,词频\n勾,gou,10\n";
  DictionaryPack pack;
  auto r = CsvDictionaryParser::Parse(csv, "t", DictTier::kDomain, &pack);
  EXPECT_TRUE(r.ok());
  EXPECT_EQ(pack.size(), 1u);
}

TEST(CsvParser, BomStripped) {
  std::string csv = "\xEF\xBB\xBFword,pinyin\n勾,gou\n";
  DictionaryPack pack;
  auto r = CsvDictionaryParser::Parse(csv, "t", DictTier::kDomain, &pack);
  EXPECT_TRUE(r.ok());
  EXPECT_EQ(pack.size(), 1u);
}

TEST(CsvParser, WeightParsing) {
  EXPECT_EQ(CsvDictionaryParser::ParseWeight("100"), 100);
  EXPECT_EQ(CsvDictionaryParser::ParseWeight("0"), 0);
  EXPECT_EQ(CsvDictionaryParser::ParseWeight(""), 0);
  EXPECT_EQ(CsvDictionaryParser::ParseWeight("-5"), 0);   // 负数无效
  EXPECT_EQ(CsvDictionaryParser::ParseWeight("abc"), 0);  // 非数字
}

TEST(CsvParser, RejectsEmptyResult) {
  DictionaryPack pack;
  auto r = CsvDictionaryParser::Parse("word,pinyin\n", "t", DictTier::kBase,
                                      &pack);
  EXPECT_FALSE(r.ok());
}

TEST(DictTier, Names) {
  EXPECT_TRUE(std::string(DictTierName(DictTier::kBase)) == "base");
  EXPECT_TRUE(std::string(DictTierName(DictTier::kDomain)) == "domain");
  EXPECT_TRUE(std::string(DictTierName(DictTier::kPrivate)) == "private");
}