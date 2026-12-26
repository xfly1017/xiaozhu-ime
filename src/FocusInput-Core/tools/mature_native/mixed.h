#ifndef MATURE_MIXED_H
#define MATURE_MIXED_H
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
namespace libime { class PinyinContext; }
namespace mature {
struct MixedSpan {
  size_t begin=0,end=0;
  bool english=false;
  std::string text;
};
struct MixedCandidate {
  std::string text;
  std::vector<MixedSpan> spans;
  float chineseScore=0;
  double englishWeight=0;
};
struct MixedResult {
  std::vector<MixedCandidate> candidates;
  bool budgetExhausted=false;
};
class EnglishLexicon {
public:
  explicit EnglishLexicon(const std::filesystem::path& path);
  MixedResult query(libime::PinyinContext& context) const;
private:
  bool fullPinyin(const std::string& word) const;
  std::unordered_map<std::string,unsigned> words_;
  std::unordered_set<std::string> syllables_;
};
}
#endif
