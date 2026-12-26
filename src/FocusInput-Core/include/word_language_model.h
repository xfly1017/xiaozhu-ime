#ifndef FOCUS_WORD_LANGUAGE_MODEL_H_
#define FOCUS_WORD_LANGUAGE_MODEL_H_
#include <cstdint>
#include <istream>
#include <string>
#include <unordered_map>
#include <vector>
namespace focus_core {
class WordLanguageModel {
 public:
  bool Load(std::istream& source);
  bool ready() const { return !records_.empty(); }
  uint32_t Id(const std::string& word) const;
  bool Supports(uint32_t previous2, uint32_t previous, uint32_t word) const;
  double Score(uint32_t previous2, uint32_t previous, uint32_t word) const;
 private:
  struct Record { uint64_t key; float probability; float backoff; };
  const Record* Find(uint64_t key) const;
  std::unordered_map<std::string, uint32_t> words_;
  std::vector<Record> records_;
};
}
#endif
