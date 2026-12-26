#include "word_language_model.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
namespace focus_core {
namespace {
bool Read32(std::istream& source, uint32_t* value) {
  unsigned char bytes[4];
  if (!source.read(reinterpret_cast<char*>(bytes), 4)) return false;
  *value = uint32_t(bytes[0]) | (uint32_t(bytes[1]) << 8) |
           (uint32_t(bytes[2]) << 16) | (uint32_t(bytes[3]) << 24);
  return true;
}
}
bool WordLanguageModel::Load(std::istream& source) {
  std::string header;
  if (!std::getline(source, header) || header != "FOCUS_WORD_LM_V1") return false;
  uint32_t words, count;
  if (!Read32(source, &words) || !Read32(source, &count) ||
      words == 0 || words >= (1u << 20) || count == 0 || count > 8000000) return false;
  WordLanguageModel next;
  for (uint32_t id = 1; id <= words; ++id) {
    uint32_t length;
    if (!Read32(source, &length) || length == 0 || length > 1024) return false;
    std::string word(length, '\0');
    if (!source.read(word.data(), length) || !next.words_.emplace(word, id).second) return false;
  }
  next.records_.reserve(count);
  uint64_t previous = 0;
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t low, high, probability, backoff;
    if (!Read32(source, &low) || !Read32(source, &high) ||
        !Read32(source, &probability) || !Read32(source, &backoff)) return false;
    Record record{};
    record.key = uint64_t(low) | (uint64_t(high) << 32);
    std::memcpy(&record.probability, &probability, 4);
    std::memcpy(&record.backoff, &backoff, 4);
    if (record.key <= previous || !std::isfinite(record.probability) ||
        !std::isfinite(record.backoff)) return false;
    previous = record.key;
    next.records_.push_back(record);
  }
  *this = std::move(next);
  return true;
}
uint32_t WordLanguageModel::Id(const std::string& word) const {
  const auto found = words_.find(word);
  return found == words_.end() ? 0 : found->second;
}
const WordLanguageModel::Record* WordLanguageModel::Find(uint64_t key) const {
  const auto found = std::lower_bound(records_.begin(), records_.end(), key,
      [](const Record& record, uint64_t value) { return record.key < value; });
  return found != records_.end() && found->key == key ? &*found : nullptr;
}
bool WordLanguageModel::Supports(uint32_t previous2, uint32_t previous, uint32_t word) const {
  if (!word) return false;
  return (previous2 && previous && Find((uint64_t(previous2) << 40) | (uint64_t(previous) << 20) | word)) ||
         (previous && Find((uint64_t(previous) << 20) | word));
}

double WordLanguageModel::Score(uint32_t previous2, uint32_t previous, uint32_t word) const {
  if (!word) word = Id("<unk>");
  double backoff = 0;
  if (previous2 && previous) {
    if (const auto* record = Find((uint64_t(previous2) << 40) | (uint64_t(previous) << 20) | word))
      return record->probability;
    if (const auto* history = Find((uint64_t(previous2) << 20) | previous)) backoff += history->backoff;
  }
  if (previous) {
    if (const auto* record = Find((uint64_t(previous) << 20) | word)) return backoff + record->probability;
    if (const auto* history = Find(previous)) backoff += history->backoff;
  }
  const auto* unigram = Find(word);
  return backoff + (unigram ? unigram->probability : -10.0);
}
}
