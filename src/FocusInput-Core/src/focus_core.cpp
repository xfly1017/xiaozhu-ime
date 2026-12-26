#include <unordered_set>
#include "focus_core.h"
#include "expression.h"
#include "number_conversion.h"
#include <ctime>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <utility>

namespace focus_core {
namespace {

constexpr char kT9[] = "22233344455566677778889999";

std::string Trim(const std::string& value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

std::string Compact(const std::string& value) {
  std::string result;
  result.reserve(value.size());
  for (char ch : value) {
    if (ch >= 'a' && ch <= 'z') result.push_back(ch);
    else if (ch >= 'A' && ch <= 'Z') result.push_back(ch - 'A' + 'a');
  }
  return result;
}

std::string ToT9(const std::string& compact) {
  std::string result;
  result.reserve(compact.size());
  for (char ch : compact) result.push_back(kT9[ch - 'a']);
  return result;
}

std::vector<std::string> SplitSyllables(const std::string& pinyin) {
  std::istringstream stream(pinyin);
  std::vector<std::string> result;
  std::string part;
  while (stream >> part) result.push_back(Compact(part));
  return result;
}

bool IsCode(char ch) {
  return (ch >= 'a' && ch <= 'z') || (ch >= '2' && ch <= '9');
}

bool Matches(char typed, char letter) {
  if (typed >= 'a' && typed <= 'z') return typed == letter;
  return typed >= '2' && typed <= '9' && typed == kT9[letter - 'a'];
}

bool MatchesPrefix(const std::string& raw, const Entry& entry) {
  if (raw.size() > entry.compact.size()) return false;
  for (size_t i = 0; i < raw.size(); ++i) {
    if (!Matches(raw[i], entry.compact[i])) return false;
  }
  return true;
}

bool MatchesEntryPrefix(const std::string& raw, const Entry& entry) {
  if (entry.compact.size() > raw.size()) return false;
  for (size_t i = 0; i < entry.compact.size(); ++i) {
    if (!Matches(raw[i], entry.compact[i])) return false;
  }
  return true;
}

bool MatchesKnowledge(const std::string& raw, const std::string& code) {
  if (raw.size() != code.size()) return false;
  for (size_t i = 0; i < raw.size(); ++i) {
    if (!Matches(raw[i], code[i])) return false;
  }
  return true;
}

size_t Utf8CharacterBytes(const std::string& text, size_t offset) {
  if (offset >= text.size()) return 0;
  const auto lead = static_cast<unsigned char>(text[offset]);
  const size_t length = lead < 0x80 ? 1 : lead >= 0xF0 && lead <= 0xF4 ? 4 :
      lead >= 0xE0 && lead <= 0xEF ? 3 : lead >= 0xC2 && lead <= 0xDF ? 2 : 0;
  if (length == 0 || offset + length > text.size()) return 0;
  for (size_t i = 1; i < length; ++i) {
    if ((static_cast<unsigned char>(text[offset + i]) & 0xC0) != 0x80) return 0;
  }
  return length;
}

std::string FirstCharacter(const std::string& text) {
  const size_t bytes = Utf8CharacterBytes(text, 0);
  return bytes == 0 ? std::string{} : text.substr(0, bytes);
}

std::string LastCharacter(const std::string& text) {
  std::string last;
  for (size_t offset = 0; offset < text.size();) {
    const size_t bytes = Utf8CharacterBytes(text, offset);
    if (bytes == 0) return {};
    last = text.substr(offset, bytes);
    offset += bytes;
  }
  return last;
}

struct CompositeMatch {
  std::string description;
  Candidate candidate;
};

CompositeMatch CompositeCandidate(const std::string& raw) {
  if (raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz'") != std::string::npos)
    return {};
  std::string compact;
  for (char ch : raw) if (ch != '\'') compact.push_back(ch);
  if (compact.rfind("sange", 0) != 0) return {};
  const std::string component = compact.substr(5);
  static const std::map<std::string, CompositeMatch> repeated = {
      {"niu", {"三个牛", {"犇", {}, "犇（bēn）"}}},
      {"mu", {"三个木", {"森", {}, "森（sēn）"}}},
      {"shui", {"三个水", {"淼", {}, "淼（miǎo）"}}},
      {"huo", {"三个火", {"焱", {}, "焱（yàn）"}}},
      {"tu", {"三个土", {"垚", {}, "垚（yáo）"}}},
      {"jin", {"三个金", {"鑫", {}, "鑫（xīn）"}}},
      {"ma", {"三个马", {"骉", {}, "骉（biāo）"}}},
      {"yang", {"三个羊", {"羴", {}, "羴（shān）"}}},
      {"yu", {"三个鱼", {"鱻", {}, "鱻（xiān）"}}},
      {"quan", {"三个犬", {"猋", {}, "猋（biāo）"}}},
      {"shi", {"三个石", {"磊", {}, "磊（lěi）"}}},
      {"ri", {"三个日", {"晶", {}, "晶（jīng）"}}},
      {"kou", {"三个口", {"品", {}, "品（pǐn）"}}},
      {"ren", {"三个人", {"众", {}, "众（zhòng）"}}},
  };
  const auto found = repeated.find(component);
  return found == repeated.end() ? CompositeMatch{} : found->second;
}

std::string Normalized(const std::string& raw) {
  std::string result;
  result.reserve(raw.size());
  for (char ch : raw) {
    if (ch >= 'A' && ch <= 'Z') ch = ch - 'A' + 'a';
    if (IsCode(ch) || ch == '\'') result.push_back(ch);
  }
  return result;
}

std::vector<std::string> SplitConfirmed(const std::string& raw) {
  std::vector<std::string> result;
  size_t start = 0;
  while (true) {
    const size_t end = raw.find('\'', start);
    result.push_back(raw.substr(start, end - start));
    if (end == std::string::npos) return result;
    start = end + 1;
  }
}

int AbbreviationCount(const std::string& raw,
                      const std::vector<std::string>& syllables,
                      bool delimited) {
  const int unreachable = std::numeric_limits<int>::max();
  std::vector<int> current(raw.size() + 1, unreachable);
  std::vector<int> next(raw.size() + 1, unreachable);
  current[0] = 0;
  for (size_t index = 0; index < syllables.size(); ++index) {
    const auto& syllable = syllables[index];
    std::fill(next.begin(), next.end(), unreachable);
    for (size_t offset = 0; offset < current.size(); ++offset) {
      if (current[offset] == unreachable) continue;
      auto advance = [&](size_t length, int shortened) {
        if (length > syllable.size() || offset + length > raw.size()) return;
        for (size_t j = 0; j < length; ++j) {
          if (!Matches(raw[offset + j], syllable[j])) return;
        }
        size_t end = offset + length;
        if (delimited && index + 1 < syllables.size()) {
          if (end >= raw.size() || raw[end] != '\'') return;
          ++end;
        }
        next[end] = std::min(next[end], current[offset] + shortened);
      };
      advance(syllable.size(), 0);
      advance(1, 1);
      if (syllable.substr(0, 2) == "zh" ||
          syllable.substr(0, 2) == "ch" ||
          syllable.substr(0, 2) == "sh") {
        advance(2, 1);
      }
    }
    current.swap(next);
  }
  return current[raw.size()] == unreachable ? -1 : current[raw.size()];
}

bool WeightGreater(const Entry& a, const Entry& b) {
  return a.weight > b.weight;
}

}  // namespace

bool Core::Load(std::istream& source) {
  bool saw_document = false;
  bool in_body = false;
  size_t loaded = 0;
  std::string line;
  while (std::getline(source, line)) {
    line = Trim(line);
    if (!in_body) {
      if (line == "---") saw_document = true;
      if (saw_document && line == "...") in_body = true;
      continue;
    }
    if (line.empty() || line[0] == '#') continue;
    const size_t first = line.find('\t');
    if (first == std::string::npos) continue;
    const size_t second = line.find('\t', first + 1);
    Entry entry;
    entry.word = Trim(line.substr(0, first));
    entry.pinyin = Trim(line.substr(first + 1, second - first - 1));
    entry.compact = Compact(entry.pinyin);
    if (entry.word.empty() || entry.compact.empty()) continue;
    entry.t9 = ToT9(entry.compact);
    entry.syllables = SplitSyllables(entry.pinyin);
    if (second != std::string::npos) {
      try { entry.weight = std::stoi(Trim(line.substr(second + 1))); }
      catch (...) { entry.weight = 0; }
    }
    entries_.push_back(std::move(entry));
    ++loaded;
  }
  prepared_ = false;
  return loaded > 0;
}

bool Core::LoadContextModel(std::istream& source) {
  if (source.peek() == 'F') return word_model_.Load(source);
  std::unordered_map<std::string, int> model;
  std::string line;
  while (std::getline(source, line)) {
    const auto tab = line.find('\t');
    if (tab == std::string::npos) return false;
    try {
      const int count = std::stoi(line.substr(tab + 1));
      if (count < 1) return false;
      model[line.substr(0, tab)] = count;
    } catch (...) { return false; }
  }
  if (model.empty()) return false;
  context_trigrams_.swap(model);
  return true;
}

void Core::Prepare() {
  // A word shared by multiple source files has one vote, while distinct readings survive.
  std::vector<Entry> unique_entries;
  std::unordered_map<std::string, size_t> unique_indices;
  for (auto& entry : entries_) {
    const auto key = entry.word + '\t' + entry.pinyin;
    const auto found = unique_indices.find(key);
    if (found == unique_indices.end()) {
      unique_indices.emplace(key, unique_entries.size());
      unique_entries.push_back(std::move(entry));
    } else {
      auto& existing = unique_entries[found->second];
      existing.weight = std::max(existing.weight, entry.weight);
    }
  }
  entries_.swap(unique_entries);
  exact_.clear();
  exact_t9_.clear();
  character_readings_.clear();
  t9_order_.clear();
  first_syllable_.clear();
  short_prefix_.clear();
  abbreviations_.clear();
  two_key_.clear();
  character_bigrams_.clear();
  contextual_bigrams_.clear();
  std::set<std::string> syllables;
  for (size_t index = 0; index < entries_.size(); ++index) {
    const auto& entry = entries_[index];
    std::string previous;
    for (size_t offset = 0; offset < entry.word.size();) {
      const size_t bytes = Utf8CharacterBytes(entry.word, offset);
      if (bytes == 0) break;
      const std::string current = entry.word.substr(offset, bytes);
      if (!previous.empty()) {
        character_bigrams_.insert(previous + current);
        if (entry.syllables.size() >= 3)
          contextual_bigrams_.insert(previous + current);
      }
      previous = current;
      offset += bytes;
    }
    exact_[entry.compact].push_back(index);
    exact_t9_[entry.t9].push_back(index);
    t9_order_.push_back(index);
    if (!entry.syllables.empty()) first_syllable_[entry.syllables.front()].push_back(index);
    const size_t max_prefix = std::min<size_t>(4, entry.compact.size() - 1);
    for (size_t length = 1; length <= max_prefix; ++length) {
      short_prefix_[entry.compact.substr(0, length)].push_back(index);
    }
    if (entry.syllables.size() == 1) {
      syllables.insert(entry.syllables.front());
      if (Utf8CharacterBytes(entry.word, 0) == entry.word.size()) {
        auto& readings = character_readings_[entry.word];
        if (std::find(readings.begin(), readings.end(), entry.syllables.front()) == readings.end())
          readings.push_back(entry.syllables.front());
      }
    }
    if (entry.syllables.size() >= 2 && entry.syllables.size() <= 6) {
      Abbreviation abbreviation{index, {}};
      for (const auto& syllable : entry.syllables) {
        if (syllable.empty()) break;
        abbreviation.initials.push_back(syllable.front());
      }
      if (abbreviation.initials.size() != entry.syllables.size()) continue;
      abbreviations_[abbreviation.initials.front()].push_back(abbreviation);
      if (abbreviation.initials.size() == 2) {
        two_key_[abbreviation.initials].push_back(abbreviation);
      }
    }
  }
  auto weight_order = [&](size_t a, size_t b) {
    return WeightGreater(entries_[a], entries_[b]);
  };
  std::sort(t9_order_.begin(), t9_order_.end(), [&](size_t a, size_t b) {
    if (entries_[a].t9 != entries_[b].t9) return entries_[a].t9 < entries_[b].t9;
    return a < b;
  });
  for (auto& item : exact_) std::stable_sort(item.second.begin(), item.second.end(), weight_order);
  for (auto& item : exact_t9_) std::stable_sort(item.second.begin(), item.second.end(), weight_order);
  for (auto& item : first_syllable_)
    std::stable_sort(item.second.begin(), item.second.end(), weight_order);
  for (auto& item : short_prefix_) {
    auto& values = item.second;
    if (values.size() > 48) {
      std::partial_sort(values.begin(), values.begin() + 48, values.end(), weight_order);
      values.resize(48);
    } else {
      std::stable_sort(values.begin(), values.end(), weight_order);
    }
  }
  syllables_.assign(syllables.begin(), syllables.end());
  prepared_ = true;
}

std::vector<size_t> Core::QueryRaw(const std::string& raw, size_t limit) const {
  std::vector<size_t> exact;
  std::vector<size_t> prefix;
  if (raw.empty()) return exact;
  if (raw.find('\'') != std::string::npos) {
    const auto parts = SplitConfirmed(raw);
    if (parts.empty() || parts.front().empty() || parts.back().empty()) return {};
    std::vector<size_t> pool;
    if (parts.front().find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos) {
      const auto found = first_syllable_.find(parts.front());
      if (found != first_syllable_.end()) pool = found->second;
    } else {
      for (const auto& item : first_syllable_) {
        if (item.first.size() != parts.front().size()) continue;
        bool same = true;
        for (size_t j = 0; j < parts.front().size(); ++j)
          if (!Matches(parts.front()[j], item.first[j])) { same = false; break; }
        if (same) pool.insert(pool.end(), item.second.begin(), item.second.end());
      }
    }
    for (size_t index : pool) {
      const auto& entry = entries_[index];
      if (entry.syllables.size() < parts.size()) continue;
      bool matches = true;
      bool complete = true;
      for (size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].size() > entry.syllables[i].size()) { matches = false; break; }
        for (size_t j = 0; j < parts[i].size(); ++j) {
          if (!Matches(parts[i][j], entry.syllables[i][j])) { matches = false; break; }
        }
        if (!matches) break;
        if (parts[i].size() != entry.syllables[i].size() ||
            i + 1 == parts.size() && entry.syllables.size() != parts.size()) complete = false;
      }
      if (matches) (complete ? exact : prefix).push_back(index);
    }
  } else if (raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos) {
    const auto found = exact_.find(raw);
    if (found != exact_.end()) exact = found->second;
    if (raw.size() <= 4) {
      const auto short_found = short_prefix_.find(raw);
      if (short_found != short_prefix_.end()) prefix = short_found->second;
    } else {
      for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& code = entries_[i].compact;
        if (code.size() > raw.size() && code.compare(0, raw.size(), raw) == 0) {
          prefix.push_back(i);
        }
      }
    }
  } else {
    const bool all_digits = raw.find_first_not_of("23456789") == std::string::npos;
    if (all_digits) {
      const auto found = exact_t9_.find(raw);
      if (found != exact_t9_.end()) exact = found->second;
      if (exact.size() < limit) {
        const auto first = std::lower_bound(t9_order_.begin(), t9_order_.end(), raw,
            [&](size_t index, const std::string& code) { return entries_[index].t9 < code; });
        for (auto it = first; it != t9_order_.end(); ++it) {
          const auto& code = entries_[*it].t9;
          if (code.compare(0, raw.size(), raw) != 0) break;
          if (code.size() > raw.size()) prefix.push_back(*it);
        }
        std::sort(prefix.begin(), prefix.end());
      }
    }
    if (!all_digits) {
      for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& entry = entries_[i];
        if (!MatchesPrefix(raw, entry)) continue;
        if (raw.size() == entry.compact.size()) exact.push_back(i);
        else prefix.push_back(i);
      }
    }
  }
  std::unordered_map<size_t, double> query_scores;
  query_scores.reserve(exact.size() + prefix.size());
  const auto cache_score = [&](size_t index) {
      const auto& entry = entries_[index];
      query_scores.emplace(index, std::log(std::max(1, entry.weight)) +
             std::min(8, SelectedCount(entry.word)));
  };
  for (size_t index : exact) cache_score(index);
  for (size_t index : prefix) cache_score(index);
  auto weight_order = [&](size_t a, size_t b) {
    return query_scores.at(a) > query_scores.at(b);
  };
  std::stable_sort(exact.begin(), exact.end(), weight_order);
  if (raw.find('\'') != std::string::npos || raw.size() > 4 ||
      raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos) {
    const size_t needed = limit > exact.size() ? limit - exact.size() : 0;
    if (raw.find_first_not_of("23456789") == std::string::npos &&
        prefix.size() > needed && needed > 0) {
      std::partial_sort(prefix.begin(), prefix.begin() + needed, prefix.end(),
                        [&](size_t a, size_t b) {
        if (weight_order(a, b)) return true;
        if (weight_order(b, a)) return false;
        return a < b;
      });
      prefix.resize(needed);
    } else {
      std::stable_sort(prefix.begin(), prefix.end(), weight_order);
    }
  }
  std::vector<size_t> result;
  result.reserve(std::min(limit, exact.size() + prefix.size()));
  for (size_t index : exact) {
    if (result.size() == limit) break;
    result.push_back(index);
  }
  for (size_t index : prefix) {
    if (result.size() == limit) break;
    result.push_back(index);
  }
  return result;
}

std::vector<Candidate> Core::Abbreviations(const std::string& raw,
                                            size_t limit) const {
  if (raw.size() < 2 || raw.front() == '\'' || raw.back() == '\'' ||
      raw.find("''") != std::string::npos) return {};
  struct Scored { size_t index; int shortened; double score; };
  std::vector<Scored> scored;
  const bool two_key = raw.size() == 2 && raw.find('\'') == std::string::npos;
  std::vector<Abbreviation> pool;
  if (two_key) {
    if (raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos) {
      const auto found = two_key_.find(raw);
      if (found != two_key_.end()) pool = found->second;
    } else {
      for (const auto& item : two_key_) {
        if (Matches(raw[0], item.first[0]) &&
            Matches(raw[1], item.first[1])) {
          pool.insert(pool.end(), item.second.begin(), item.second.end());
        }
      }
    }
  } else if (IsCode(raw.front())) {
    if (raw.front() >= 'a' && raw.front() <= 'z') {
      const auto found = abbreviations_.find(raw.front());
      if (found != abbreviations_.end()) pool = found->second;
    } else {
      for (const auto& item : abbreviations_) {
        if (Matches(raw.front(), item.first)) {
          pool.insert(pool.end(), item.second.begin(), item.second.end());
        }
      }
    }
  }
  const size_t part_count = std::count(raw.begin(), raw.end(), '\'') + 1;
  for (const auto& abbreviation : pool) {
    const auto& entry = entries_[abbreviation.entry_index];
    if (raw.find('\'') != std::string::npos &&
        entry.syllables.size() != part_count) continue;
    if (raw.size() < entry.syllables.size() ||
        raw.size() > entry.compact.size() + part_count - 1) continue;
    const int shortened = AbbreviationCount(raw, entry.syllables,
                                            raw.find('\'') != std::string::npos);
    if (shortened <= 0) continue;
    const double score = std::log(std::max(1, entry.weight)) +
                         std::min(8, SelectedCount(entry.word));
    scored.push_back({abbreviation.entry_index, shortened, score});
  }
  std::stable_sort(scored.begin(), scored.end(), [&](const Scored& a, const Scored& b) {
    if (!two_key && a.shortened != b.shortened) return a.shortened < b.shortened;
    return a.score > b.score;
  });
  std::vector<Candidate> result;
  std::unordered_set<std::string> seen_words;
  auto append = [&](const Candidate& item) {
    if (result.size() < limit && seen_words.insert(item.word).second)
      result.push_back(item);
  };
  for (const auto& item : scored) {
    Candidate candidate{entries_[item.index].word, {}};
    candidate.match_cost = 1;
    append(candidate);
    if (result.size() == limit) break;
  }
  return result;
}

std::vector<Candidate> Core::PrefixPhrases(const std::string& raw,
                                           size_t limit) const {
  std::vector<size_t> pool;
  const size_t quote = raw.find('\'');
  if (quote != std::string::npos) {
    const std::string first = raw.substr(0, quote);
    if (first.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos) {
      const auto found = first_syllable_.find(first);
      if (found != first_syllable_.end()) pool = found->second;
    } else {
      for (const auto& item : first_syllable_) {
        if (item.first.size() != first.size()) continue;
        bool matches = true;
        for (size_t i = 0; i < first.size(); ++i)
          if (!Matches(first[i], item.first[i])) { matches = false; break; }
        if (matches) pool.insert(pool.end(), item.second.begin(), item.second.end());
      }
    }
  } else if (raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos) {
    for (size_t length = 1; length <= raw.size(); ++length) {
      const auto found = exact_.find(raw.substr(0, length));
      if (found != exact_.end()) pool.insert(pool.end(), found->second.begin(), found->second.end());
    }
  } else if (raw.find_first_not_of("23456789") == std::string::npos) {
    for (size_t length = 1; length <= raw.size(); ++length) {
      const auto found = exact_t9_.find(raw.substr(0, length));
      if (found != exact_t9_.end()) pool.insert(pool.end(), found->second.begin(), found->second.end());
    }
  } else {
    const auto first = raw.substr(0, raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz"));
    const auto found = first_syllable_.find(first);
    if (!first.empty() && found != first_syllable_.end()) pool = found->second;
  }
  std::vector<std::pair<Candidate, int>> matches;
  for (size_t index : pool) {
    const auto& entry = entries_[index];
    if (entry.syllables.size() < 2) continue;
    std::set<size_t> boundaries;
    size_t length = 0;
    for (size_t i = 0; i + 1 < entry.syllables.size(); ++i) {
      length += entry.syllables[i].size();
      boundaries.insert(length);
    }
    size_t typed = 0;
    size_t spelled = 0;
    while (typed < raw.size() && spelled < entry.compact.size()) {
      const char ch = raw[typed];
      if (ch == '\'') {
        if (boundaries.count(spelled) == 0) break;
      } else if (Matches(ch, entry.compact[spelled])) {
        ++spelled;
      } else break;
      ++typed;
    }
    if (spelled != entry.compact.size()) continue;
    std::string suffix = raw.substr(typed);
    while (!suffix.empty() && suffix.front() == '\'') suffix.erase(suffix.begin());
    matches.push_back({{entry.word, suffix}, entry.weight});
  }
  std::stable_sort(matches.begin(), matches.end(),
                   [](const auto& a, const auto& b) { return a.second > b.second; });
  std::vector<Candidate> result;
  std::unordered_set<std::string> seen_words;
  auto append = [&](const Candidate& item) {
    if (result.size() < limit && seen_words.insert(item.word).second)
      result.push_back(item);
  };
  for (const auto& item : matches) append(item.first);
  return result;
}

std::vector<Candidate> Core::DelimitedPhrases(const std::string& raw,
                                              size_t limit) const {
  const auto parts = SplitConfirmed(raw);
  if (parts.size() < 2) return {};
  for (const auto& part : parts) if (part.empty()) return {};
  std::vector<size_t> pool;
  if (parts.front().find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos) {
    const auto found = first_syllable_.find(parts.front());
    if (found != first_syllable_.end()) pool = found->second;
  } else {
    for (const auto& item : first_syllable_) {
      if (item.first.size() != parts.front().size()) continue;
      bool matches = true;
      for (size_t i = 0; i < parts.front().size(); ++i)
        if (!Matches(parts.front()[i], item.first[i])) { matches = false; break; }
      if (matches) pool.insert(pool.end(), item.second.begin(), item.second.end());
    }
  }
  std::vector<size_t> phrases;
  for (size_t index : pool) {
    const auto& entry = entries_[index];
    const size_t count = entry.syllables.size();
    if (count < 2 || count > parts.size()) continue;
    bool matches = true;
    for (size_t i = 0; i < count; ++i) {
      if (parts[i].size() > entry.syllables[i].size() ||
          i + 1 < count && parts[i].size() != entry.syllables[i].size()) {
        matches = false; break;
      }
      for (size_t j = 0; j < parts[i].size(); ++j) {
        if (!Matches(parts[i][j], entry.syllables[i][j])) { matches = false; break; }
      }
      if (!matches) break;
    }
    if (matches) phrases.push_back(index);
  }
  std::stable_sort(phrases.begin(), phrases.end(), [&](size_t a, size_t b) {
    const auto& x = entries_[a];
    const auto& y = entries_[b];
    if (x.syllables.size() != y.syllables.size())
      return x.syllables.size() > y.syllables.size();
    return x.weight > y.weight;
  });
  std::vector<Candidate> result;
  std::unordered_set<std::string> seen_words;
  auto append = [&](const Candidate& item) {
    if (result.size() < limit && seen_words.insert(item.word).second)
      result.push_back(item);
  };
  for (size_t index : phrases) {
    const auto& entry = entries_[index];
    std::string suffix;
    for (size_t i = entry.syllables.size(); i < parts.size(); ++i) {
      if (!suffix.empty()) suffix.push_back('\'');
      suffix += parts[i];
    }
    append({entry.word, suffix});
  }
  if (parts.size() >= 4 && std::none_of(phrases.begin(), phrases.end(), [&](size_t index) {
        return entries_[index].syllables.size() == parts.size();
      })) {
    for (size_t split = 2; split + 2 <= parts.size(); ++split) {
      std::vector<size_t> left;
      for (size_t index : phrases) {
        if (entries_[index].syllables.size() == split && left.size() < 3)
          left.push_back(index);
      }
      if (left.empty()) continue;
      const auto& first = parts[split];
      if (first.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos)
        continue;
      const auto found = first_syllable_.find(first);
      if (found == first_syllable_.end()) continue;
      std::vector<size_t> right;
      for (size_t index : found->second) {
        const auto& spelling = entries_[index].syllables;
        if (spelling.size() != parts.size() - split || spelling.size() < 2) continue;
        bool matches = true;
        for (size_t i = 0; i < spelling.size(); ++i) {
          const auto& part = parts[split + i];
          if (part.size() > spelling[i].size() ||
              (i + 1 < spelling.size() && part.size() != spelling[i].size())) {
            matches = false; break;
          }
          for (size_t j = 0; matches && j < part.size(); ++j) {
            if (!Matches(part[j], spelling[i][j])) matches = false;
          }
        }
        if (matches) right.push_back(index);
      }
      std::stable_sort(right.begin(), right.end(), [&](size_t a, size_t b) {
        return entries_[a].weight > entries_[b].weight;
      });
      for (size_t a : left) {
        for (size_t i = 0; i < std::min<size_t>(3, right.size()); ++i)
          append({entries_[a].word + entries_[right[i]].word, {}});
      }
    }
  }
  return result;
}

std::vector<Core::PathWord> Core::BestT9Words(const std::string& digits) const {
  const bool is_digits = digits.find_first_not_of("23456789") == std::string::npos;
  const bool is_letters = digits.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos;
  if (digits.size() < 4 || (!is_digits && !is_letters)) return {};
  const auto& word_index = is_digits ? exact_t9_ : exact_;
  const size_t length = digits.size();
  std::vector<double> scores(length + 1, -std::numeric_limits<double>::infinity());
  std::vector<size_t> chosen(length, entries_.size());
  scores[length] = 0.0;
  for (size_t start = length; start-- > 0;) {
    for (size_t end = start + 1; end <= std::min(length, start + 24); ++end) {
      if (!std::isfinite(scores[end])) continue;
      const auto found = word_index.find(digits.substr(start, end - start));
      if (found == word_index.end() || found->second.empty()) continue;
      const size_t index = found->second.front();
      const auto& entry = entries_[index];
      const double score = std::log(std::max(1, entry.weight)) - 25.0 +
                           3.0 * (entry.syllables.size() - 1) + scores[end];
      if (score > scores[start]) {
        scores[start] = score;
        chosen[start] = index;
      }
    }
  }
  if (chosen[0] == entries_.size()) return {};
  std::vector<PathWord> words;
  for (size_t offset = 0; offset < length;) {
    const size_t index = chosen[offset];
    if (index == entries_.size()) return {};
    const size_t end = offset + (is_digits ? entries_[index].t9.size() : entries_[index].compact.size());
    words.push_back({index, offset, end});
    offset = end;
  }
  return words;
}

std::vector<Candidate> Core::SentenceCandidates(const std::string& raw,
                                                 size_t limit) const {
  if (raw.size() < 6 || raw.size() > 64 || limit == 0 ||
      raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos) return {};
  struct Path {
    std::string word;
    std::string last;
    double score = 0.0;
    size_t pieces = 0;
    size_t syllables = 0;
  };
  if (!context_trigrams_.empty()) {
    std::vector<std::vector<Path>> paths(raw.size() + 1);
    paths[0].push_back({});
    for (size_t start = 0; start < raw.size(); ++start) {
      for (const auto& before : paths[start]) {
        for (size_t end = start + 1; end <= std::min(raw.size(), start + 24); ++end) {
          auto found = exact_.find(raw.substr(start, end - start));
          if (found == exact_.end()) continue;
          for (size_t i = 0; i < std::min<size_t>(8, found->second.size()); ++i) {
            const auto& entry = entries_[found->second[i]];
            std::string joined = before.word + entry.word;
            std::vector<size_t> offsets;
            for (size_t pos = 0; pos < joined.size();) {
              offsets.push_back(pos);
              const size_t bytes = Utf8CharacterBytes(joined, pos);
              if (!bytes) break;
              pos += bytes;
            }
            double evidence = 0;
            for (size_t j = 0; j + 2 < offsets.size(); ++j) {
              const size_t end_byte = j + 3 < offsets.size() ? offsets[j + 3] : joined.size();
              if (offsets[j] >= before.word.size() || end_byte <= before.word.size()) continue;
              const auto gram = context_trigrams_.find(joined.substr(offsets[j], end_byte - offsets[j]));
              if (gram != context_trigrams_.end()) evidence += std::log1p(gram->second);
            }
            paths[end].push_back({joined, {}, before.score + std::log1p(std::max(0, entry.weight)) - 20.0 + 2.0 * evidence,
                                  before.pieces + 1, before.syllables + entry.syllables.size()});
          }
        }
      }
      for (size_t end = start + 1; end <= std::min(raw.size(), start + 24); ++end) {
        auto& target = paths[end];
        std::stable_sort(target.begin(), target.end(), [](const Path& a, const Path& b) { return a.score > b.score; });
        std::set<std::string> seen;
        target.erase(std::remove_if(target.begin(), target.end(), [&](const Path& p) { return !seen.insert(p.word).second; }), target.end());
        if (target.size() > 64) target.resize(64);
      }
    }
    std::vector<Candidate> result;
    const auto& complete = paths.back();
    if (!complete.empty() && complete[0].pieces >= 2 && complete[0].score > 0 &&
        (complete.size() == 1 || complete[0].score - complete[1].score >= 2.0))
      AddCandidate(result, {complete[0].word, {}}, limit);
    if (!result.empty()) return result;
  }
  std::vector<std::vector<Path>> paths(raw.size() + 1);
  paths[0].push_back({});
  auto append = [&](size_t end, const Path& before, size_t index, bool partial) {
    const auto& entry = entries_[index];
    const std::string first = FirstCharacter(entry.word);
    const std::string last = LastCharacter(entry.word);
    if (first.empty() || last.empty()) return;
    const bool unseen = !before.last.empty() &&
        character_bigrams_.count(before.last + first) == 0;
    static const std::set<std::string> connectors = {"都", "了"};
    if (unseen && connectors.count(before.last) == 0) return;
    Path next{before.word + entry.word, last,
              before.score + std::log(std::max(1, entry.weight)) +
                  2.0 * entry.syllables.size() - 25.0 -
                  (entry.syllables.size() == 1 ? 3.0 : 0.0) -
                   (partial ? 2.0 : 0.0) - (unseen ? 7.0 : 0.0) -
                   (partial && !before.last.empty() &&
                    contextual_bigrams_.count(before.last + first) == 0 ? 3.0 : 0.0),
              before.pieces + 1, before.syllables + entry.syllables.size()};
    auto& target = paths[end];
    if (std::any_of(target.begin(), target.end(), [&](const Path& old) {
          return old.word == next.word && old.score >= next.score;
        })) return;
    target.erase(std::remove_if(target.begin(), target.end(), [&](const Path& old) {
      return old.word == next.word;
    }), target.end());
    target.push_back(std::move(next));
    std::stable_sort(target.begin(), target.end(), [](const Path& a, const Path& b) {
      return a.score > b.score;
    });
    if (target.size() > 32) target.resize(32);
  };
  for (size_t start = 0; start < raw.size(); ++start) {
    if (paths[start].empty()) continue;
    for (size_t end = start + 1; end <= std::min(raw.size(), start + 24); ++end) {
      const std::string code = raw.substr(start, end - start);
      const auto exact = exact_.find(code);
      if (exact != exact_.end()) {
        for (const auto& before : paths[start]) {
          for (size_t i = 0; i < std::min<size_t>(6, exact->second.size()); ++i)
            append(end, before, exact->second[i], false);
        }
      }
      if (end == raw.size() && code.size() <= 4) {
        const auto prefix = short_prefix_.find(code);
        if (prefix != short_prefix_.end()) {
          for (const auto& before : paths[start]) {
            for (size_t i = 0; i < prefix->second.size(); ++i) {
              const size_t index = prefix->second[i];
              const auto& syllables = entries_[index].syllables;
              if (syllables.size() > 1 && code.size() <= syllables.front().size()) continue;
              append(end, before, index, true);
            }
          }
        }
      }
    }
  }
  std::vector<Candidate> result;
  for (const auto& path : paths.back()) {
    if (path.pieces >= 2 && path.syllables >= 3)
      AddCandidate(result, {path.word, {}}, limit);
  }
  return result;
}

bool Core::MatchesLearnedSpelling(const std::string& word,
                                  const std::string& spelling) const {
  std::vector<size_t> positions{0};
  for (size_t offset = 0; offset < word.size();) {
    const size_t bytes = Utf8CharacterBytes(word, offset);
    if (bytes == 0) return false;
    const auto found = character_readings_.find(word.substr(offset, bytes));
    if (found == character_readings_.end()) return false;
    std::vector<size_t> next;
    for (size_t position : positions) {
      for (const auto& reading : found->second) {
        if (spelling.compare(position, reading.size(), reading) == 0)
          next.push_back(position + reading.size());
      }
    }
    if (next.empty()) return false;
    std::sort(next.begin(), next.end());
    next.erase(std::unique(next.begin(), next.end()), next.end());
    positions = std::move(next);
    offset += bytes;
  }
  return std::binary_search(positions.begin(), positions.end(), spelling.size());
}

void Core::AddCandidate(std::vector<Candidate>& out,
                        const Candidate& item, size_t limit) const {
  if (out.size() >= limit) return;
  for (auto& old : out) if (old.word == item.word) {
    if (old.suffix == item.suffix) old.match_cost = std::min(old.match_cost, item.match_cost);
    if (old.suffix == item.suffix && old.decoded_spelling.empty()) {
      old.decoded_spelling = item.decoded_spelling;
      old.supported_completion = item.supported_completion;
    }
    return;
  }
  out.push_back(item);
}

void Core::SetKnowledge(std::vector<KnowledgeEntry> entries) {
  knowledge_ = std::move(entries);
}

std::string Core::DisplayPreedit(const std::string& raw_input) const {
  const std::string raw = Normalized(raw_input);
  if (raw.find_first_of("23456789") == std::string::npos) {
    std::string visible = raw;
    std::replace(visible.begin(), visible.end(), '\'', ' ');
    return visible;
  }
  if (raw.find('\'') != std::string::npos) {
    std::string visible;
    for (const auto& part : SplitConfirmed(raw)) {
      const auto displayed = DisplayPreedit(part);
      if (displayed.empty()) continue;
      if (!visible.empty()) visible.push_back(' ');
      visible += displayed;
    }
    return visible;
  }
  const auto sentence = BestT9Words(raw);
  if (!sentence.empty()) {
    std::string visible;
    for (const auto& word : sentence) {
      if (!visible.empty()) visible.push_back(' ');
      visible += entries_[word.entry_index].pinyin;
    }
    return visible;
  }
  size_t matched_length = raw.size();
  auto matches = QueryRaw(raw, 1);
  if (matches.empty()) {
    size_t best = entries_.size();
    matched_length = 0;
    std::vector<size_t> shorter;
    const bool pure_t9 = raw.find_first_not_of("23456789") == std::string::npos;
    if (pure_t9) {
      for (size_t length = raw.size(); length-- > 1;) {
        const auto found = exact_t9_.find(raw.substr(0, length));
        if (found != exact_t9_.end()) {
          shorter = found->second;
          break;
        }
      }
    }
    for (size_t cursor = 0; cursor < (pure_t9 ? shorter.size() : entries_.size()); ++cursor) {
      const size_t index = pure_t9 ? shorter[cursor] : cursor;
      const auto& entry = entries_[index];
      const size_t length = entry.compact.size();
      if (length >= raw.size() || length < matched_length)
        continue;
      if (!MatchesEntryPrefix(raw, entry)) continue;
      if (best == entries_.size() || length > matched_length ||
          length == matched_length && entry.weight > entries_[best].weight) {
        best = index;
        matched_length = length;
      }
    }
    if (best != entries_.size()) matches.push_back(best);
  }
  if (!matches.empty()) {
    std::string visible;
    size_t letters = 0;
    for (char ch : entries_[matches.front()].pinyin) {
      if (letters >= matched_length) break;
      if (ch >= 'a' && ch <= 'z') ++letters;
      visible.push_back(ch);
    }
    visible = Trim(visible);
    if (matched_length < raw.size()) {
      const auto tail = DisplayPreedit(raw.substr(matched_length));
      if (!tail.empty()) visible += (visible.empty() ? "" : " ") + tail;
    }
    return visible;
  }
  std::string visible;
  constexpr char defaults[] = "adgjmptw";
  for (char ch : raw) {
    if (ch >= '2' && ch <= '9') {
      const auto single = QueryRaw(std::string(1, ch), 1);
      visible.push_back(single.empty() ? defaults[ch - '2'] :
                        entries_[single.front()].compact.front());
    } else {
      visible.push_back(ch);
    }
  }
  return visible;
}

std::vector<SegmentOption> Core::Segments(const std::string& raw_input) const {
  if (!prepared_) return {};
  const std::string raw = Normalized(raw_input);
  if (raw.empty()) return {};
  const auto first_digit = raw.find_first_of("23456789");
  if (first_digit == std::string::npos && raw.find('\'') == std::string::npos) {
    if (raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos)
      return {};
    if (std::binary_search(syllables_.begin(), syllables_.end(), raw))
      return {{raw, raw}};
    std::vector<std::string> prefixes;
    for (const auto& syllable : syllables_) {
      if (syllable.size() < raw.size() && raw.compare(0, syllable.size(), syllable) == 0)
        prefixes.push_back(syllable);
    }
    std::stable_sort(prefixes.begin(), prefixes.end(),
                     [](const auto& a, const auto& b) { return a.size() > b.size(); });
    std::vector<SegmentOption> result;
    for (const auto& syllable : prefixes) {
      if (result.size() == 12) break;
      result.push_back({syllable, syllable + "'" + raw.substr(syllable.size())});
    }
    return result;
  }

  const size_t apostrophe = raw.rfind('\'', first_digit == std::string::npos
                                           ? std::string::npos : first_digit);
  const size_t start = apostrophe == std::string::npos ? 0 : apostrophe + 1;
  const size_t found_end = raw.find('\'', start);
  const size_t end = found_end == std::string::npos ? raw.size() : found_end;
  const std::string head = raw.substr(0, start);
  const std::string tail = raw.substr(end);
  const std::string segment = raw.substr(start, end - start);
  const size_t letter_end = segment.find_first_not_of("abcdefghijklmnopqrstuvwxyz");
  const size_t letters_end = letter_end == std::string::npos ? segment.size() : letter_end;
  const std::string letters = segment.substr(0, letters_end);
  const std::string remaining = segment.substr(letters_end);
  if (segment.empty() ||
      remaining.find_first_not_of("23456789") != std::string::npos) return {};
  const std::string digits = ToT9(letters) + remaining;
  if (digits.empty()) return {};

  std::vector<SegmentOption> choices;
  auto add = [&](const std::string& label, const std::string& replacement,
                 bool replace) {
    for (auto& choice : choices) {
      if (choice.label == label) {
        if (replace) choice.replacement = replacement;
        return;
      }
    }
    choices.push_back({label, replacement});
  };
  for (const auto& syllable : syllables_) {
    const std::string code = ToT9(syllable);
    if (digits.compare(0, code.size(), code) == 0) {
      const std::string leftover = digits.substr(code.size());
      add(syllable, syllable + (leftover.empty() ? "" : "'" + leftover), true);
    } else if (code.compare(0, digits.size(), digits) == 0) {
      const std::string prefix = syllable.substr(0, digits.size());
      add(prefix, prefix, false);
    }
  }
  constexpr const char* groups[] = {"abc", "def", "ghi", "jkl", "mno", "pqrs", "tuv", "wxyz"};
  for (char initial : std::string(groups[digits.front() - '2'])) {
    const std::string label(1, initial);
    const std::string leftover = digits.substr(1);
    add(label, label + (leftover.empty() ? "" : "'" + leftover), false);
  }
  std::sort(choices.begin(), choices.end(), [&](const auto& a, const auto& b) {
    if (a.label.size() != b.label.size()) return a.label.size() > b.label.size();
    const bool a_full = std::binary_search(syllables_.begin(), syllables_.end(), a.label);
    const bool b_full = std::binary_search(syllables_.begin(), syllables_.end(), b.label);
    if (a_full != b_full) return a_full;
    return a.label < b.label;
  });
  std::string current;
  for (const auto& syllable : syllables_) {
    if (letters.compare(0, syllable.size(), syllable) == 0 &&
        syllable.size() > current.size()) current = syllable;
  }
  const auto preferred = std::find_if(choices.begin(), choices.end(),
                                      [&](const auto& choice) { return choice.label == current; });
  if (preferred != choices.end()) std::rotate(choices.begin(), preferred, preferred + 1);
  for (auto& choice : choices) choice.replacement = head + choice.replacement + tail;
  return choices;
}

std::vector<Candidate> Core::BaseCandidates(const std::string& raw_input,
                                         size_t limit) const {
  std::vector<Candidate> result;
  std::unordered_map<std::string, size_t> seen_words;
  auto append = [&](const Candidate& item) {
    const auto found = seen_words.find(item.word);
    if (found != seen_words.end()) {
      auto& old = result[found->second];
      if (old.suffix == item.suffix) old.match_cost = std::min(old.match_cost, item.match_cost);
      return;
    }
    if (result.size() >= limit) return;
    seen_words.emplace(item.word, result.size());
    result.push_back(item);
  };
  if (!prepared_ || limit == 0) return result;
  const std::string raw = Normalized(raw_input);
  if (raw.empty()) return result;
  std::string preferred = PreferredPhrase(raw);
  if (preferred.empty() && raw.size() >= 4 &&
      raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos) {
    const std::string digits = ToT9(raw);
    const std::string digit_preferred = PreferredPhrase(digits);
    if (!digit_preferred.empty()) {
      if (MatchesLearnedSpelling(digit_preferred, raw)) preferred = digit_preferred;
    }
  }
  if (!preferred.empty()) append({preferred, {}});
  if (word_model_.ready()) {
    auto words = WordCandidates(raw, std::min<size_t>(6, limit), {}, true);
    if (words.empty()) words = WordCandidates(raw, std::min<size_t>(6, limit), {}, true);
    for (const auto& item : words)
      append(item);
  }
  const auto matches = QueryRaw(raw, limit);
  if (raw.find('\'') == std::string::npos) {
    // Exact dictionary readings precede synthesized and unfinished paths on both keyboards.
    for (size_t index : matches) {
      if (entries_[index].compact.size() == raw.size())
        append({entries_[index].word, {}});
    }
  }
  const auto t9_words = word_model_.ready() ? std::vector<PathWord>{} : BestT9Words(raw);
  if (!t9_words.empty()) {
    std::string sentence;
    for (const auto& word : t9_words) sentence += entries_[word.entry_index].word;
    append({sentence, {}});
  }
  const auto sentence_candidates = word_model_.ready() ? std::vector<Candidate>{} :
      SentenceCandidates(raw, std::min<size_t>(3, limit));
  for (const auto& item : sentence_candidates) append(item);
  if (raw.find('\'') == std::string::npos) {
    for (const auto& item : knowledge_) {
      if (MatchesKnowledge(raw, item.code))
        append({item.word, {}});
    }
  }
  auto finish = [&]() {
    return result;
  };
  if (raw.find('\'') != std::string::npos) {
    for (const auto& item : DelimitedPhrases(raw, limit)) append(item);
    for (const auto& item : PrefixPhrases(raw, limit)) append(item);
    for (const auto& item : Abbreviations(raw, limit)) append(item);
    const auto parts = SplitConfirmed(raw);
    if (!parts.empty()) {
      const bool digits = parts.front().find_first_not_of("23456789") == std::string::npos;
      const auto& word_index = digits ? exact_t9_ : exact_;
      const auto found = word_index.find(parts.front());
      if (found != word_index.end()) {
        const std::string suffix = raw.substr(parts.front().size() + 1);
        for (size_t index : found->second) {
          if (entries_[index].syllables.size() == 1)
            append({entries_[index].word, suffix});
        }
      }
    }
    return finish();
  }
  for (size_t index : matches) {
    if (entries_[index].compact.size() == raw.size()) {
      append({entries_[index].word, {}});
    }
  }
  for (const auto& candidate : Abbreviations(raw, limit)) {
    append(candidate);
  }
  for (size_t index : matches) {
    if (entries_[index].compact.size() != raw.size()) {
      Candidate candidate{entries_[index].word, {}};
      candidate.match_cost = 2;
      append(candidate);
    }
  }
  for (const auto& item : PrefixPhrases(raw, limit)) append(item);
  if (raw.find('\'') == std::string::npos &&
      raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos) {
    std::string first;
    for (const auto& syllable : syllables_) {
      if (syllable.size() < raw.size() && syllable.size() > first.size() &&
          raw.compare(0, syllable.size(), syllable) == 0) first = syllable;
    }
    if (!first.empty()) {
      const auto found = exact_.find(first);
      if (found != exact_.end()) {
        for (size_t index : found->second) {
          append({entries_[index].word, raw.substr(first.size())});
          if (result.size() == limit) break;
        }
      }
    }
  } else if (raw.find_first_not_of("23456789") == std::string::npos) {
    std::string first;
    for (const auto& syllable : syllables_) {
      const auto code = ToT9(syllable);
      if (code.size() < raw.size() && code.size() > first.size() &&
          raw.compare(0, code.size(), code) == 0) first = code;
    }
    if (!first.empty()) {
      const auto found = exact_t9_.find(first);
      if (found != exact_t9_.end()) {
        for (size_t index : found->second) {
          append({entries_[index].word, raw.substr(first.size())});
          if (result.size() == limit) break;
        }
      }
    }
  }
  return finish();
}

std::vector<Candidate> Core::Candidates(const std::string& raw, size_t limit,
                                       const std::string& context, bool characters) const {
  if (characters) return CharacterCandidates(raw, limit);
  if (limit == 0) return {};
  if (raw.size() == 1 && raw[0] >= 'A' && raw[0] <= 'Z') {
    std::vector<Candidate> result{{raw, {}}};
    if (limit > 1) result.push_back({std::string(1, raw[0] - 'A' + 'a'), {}});
    return result;
  }
  if (!raw.empty() && raw.front() == '=') {
    const auto numeric = raw.substr(1);
    std::vector<Candidate> result{{numeric, {}}};
    for (const auto& converted : ConvertNumber(numeric)) {
      if (result.size() < limit) result.push_back({converted, {}});
    }
    return result;
  }
  const auto calculated = CalculateExpression(raw);
  if (!calculated.empty()) {
    std::vector<Candidate> result{{calculated, {}}};
    if (limit > 1) result.push_back({raw, {}});
    return result;
  }
  auto finish = [&](std::vector<Candidate> values) {
    if (raw == "riqi" || raw == "jintian" || raw == "shijian" || raw == "xianzai") {
      const auto now = std::time(nullptr);
      std::tm local{};
#ifdef _WIN32
      const bool valid = localtime_s(&local, &now) == 0;
#else
      const bool valid = localtime_r(&now, &local) != nullptr;
#endif
      if (valid) {
        char formatted[32] = {};
        std::strftime(formatted, sizeof(formatted), raw == "shijian" || raw == "xianzai" ? "%H:%M:%S" : "%Y-%m-%d", &local);
        values.insert(values.begin() + std::min<size_t>(1, values.size()), {formatted, {}});
        if (raw == "riqi" || raw == "jintian") {
          const auto date = std::to_string(local.tm_year + 1900) + "年" + std::to_string(local.tm_mon + 1) + "月" + std::to_string(local.tm_mday) + "日";
          values.insert(values.begin() + std::min<size_t>(2, values.size()), {date, {}});
        }
      }
    }
    AddFallbackCorrections(raw, context, &values);
    AddCorrections(raw, context, &values);
    return ArrangeCandidates(raw, values, limit);
  };
  auto fallback = BaseCandidates(raw, limit);
  if (word_model_.ready() && !context.empty()) {
    std::vector<Candidate> result;
    const auto preferred = PreferredPhrase(raw);
    if (!preferred.empty()) AddCandidate(result, {preferred, {}}, limit);
    for (const auto& candidate : WordCandidates(raw, std::min<size_t>(6, limit), context, true))
      AddCandidate(result, candidate, limit);
    for (const auto& candidate : fallback) AddCandidate(result, candidate, limit);
    return finish(std::move(result));
  }
  if (context.empty() || !prepared_ || limit == 0 || raw.empty() || raw.size() > 64 ||
      (raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos &&
       raw.find_first_not_of("23456789") != std::string::npos)) return finish(std::move(fallback));
  const bool digits = raw.find_first_not_of("23456789") == std::string::npos;
  const auto& index = digits ? exact_t9_ : exact_;
  struct Path { std::string word; double score; int evidence; };
  std::vector<std::vector<Path>> paths(raw.size() + 1);
  paths[0].push_back({"", 0.0, 0});
  auto score_text = [&](const std::string& before, const std::string& after) {
    const std::string joined = before + after;
    std::vector<size_t> offsets;
    for (size_t p = 0; p < joined.size();) {
      offsets.push_back(p);
      const auto bytes = Utf8CharacterBytes(joined, p);
      if (!bytes) break;
      p += bytes;
    }
    double score = 0;
    int evidence = 0;
    for (size_t i = 0; i + 2 < offsets.size(); ++i) {
      const auto end = i + 3 < offsets.size() ? offsets[i + 3] : joined.size();
      if (end <= before.size()) continue;
      const auto found = context_trigrams_.find(joined.substr(offsets[i], end - offsets[i]));
      if (found != context_trigrams_.end()) {
        score += 3.0 * std::log1p(found->second);
        ++evidence;
      } else score -= 4.0;
    }
    return std::make_pair(score, evidence);
  };
  // Stateless context is supplied by each session; rollback cannot leave stale model state.
  size_t tail_start = context.size() > 96 ? context.size() - 96 : 0;
  while (tail_start < context.size() &&
         (static_cast<unsigned char>(context[tail_start]) & 0xc0) == 0x80) ++tail_start;
  const auto tail = context.substr(tail_start);
  for (size_t start = 0; start < raw.size(); ++start) {
    auto& current = paths[start];
    std::stable_sort(current.begin(), current.end(), [](const Path& a, const Path& b) {
      return a.score > b.score;
    });
    if (current.size() > 24) current.resize(24);
    for (size_t end = start + 1; end <= raw.size(); ++end) {
      const auto found = index.find(raw.substr(start, end - start));
      if (found == index.end()) continue;
      for (const auto& before : current) {
        for (size_t i = 0; i < std::min<size_t>(8, found->second.size()); ++i) {
          const auto& entry = entries_[found->second[i]];
          const auto language = score_text(tail + before.word, entry.word);
          Path next{before.word + entry.word,
            before.score + std::log1p(std::max(0, entry.weight)) - 16.0 + language.first,
            before.evidence + language.second};
          auto& target = paths[end];
          const auto duplicate = std::find_if(target.begin(), target.end(), [&](const Path& p) {
            return p.word == next.word;
          });
          if (duplicate == target.end()) target.push_back(std::move(next));
          else if (duplicate->score < next.score) *duplicate = std::move(next);
          if (target.size() > 48) {
            std::stable_sort(target.begin(), target.end(), [](const Path& a, const Path& b) {
              return a.score > b.score;
            });
            target.resize(24);
          }
        }
      }
    }
  }
  auto& complete = paths.back();
  std::stable_sort(complete.begin(), complete.end(), [](const Path& a, const Path& b) {
    return a.score > b.score;
  });
  std::vector<Candidate> result;
  const auto preferred = PreferredPhrase(raw);
  if (!preferred.empty()) AddCandidate(result, {preferred, {}}, limit);
  // Promote only complete paths with corpus evidence; retain original selectable segments.
  for (const auto& path : complete) {
    if (path.evidence > 0) AddCandidate(result, {path.word, {}}, std::min<size_t>(3, limit));
  }
  for (const auto& candidate : fallback) AddCandidate(result, candidate, limit);
  return finish(std::move(result));
}

std::vector<Candidate> Core::WordCandidates(const std::string& raw, size_t limit,
                                          const std::string& context, bool include_prefix) const {
  if (!prepared_ || limit == 0 || raw.empty() || raw.size() > 64) return {};
  const bool digits = raw.find_first_not_of("23456789") == std::string::npos;
  if (!digits && raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos) return {};
  struct Path { std::string word; uint32_t previous2; uint32_t previous; double score; bool supported = false; bool coherent = true; };
  uint32_t previous = word_model_.Id("<s>"), previous2 = 0;
  std::vector<uint32_t> history;
  size_t end = context.size();
  while (end > 0 && history.size() < 2) {
    size_t matched = end;
    for (size_t start = end > 96 ? end - 96 : 0; start < end; ++start) {
      if ((static_cast<unsigned char>(context[start]) & 0xc0) == 0x80) continue;
      const auto id = word_model_.Id(context.substr(start, end - start));
      if (id) { history.push_back(id); matched = start; break; }
    }
    if (matched == end) break;
    end = matched;
  }
  if (!history.empty()) previous = history[0];
  if (history.size() > 1) previous2 = history[1];
  std::vector<std::vector<Path>> paths(raw.size() + 1);
  paths[0].push_back({{}, previous2, previous, 0});
  const auto& index = digits ? exact_t9_ : exact_;
  auto prune = [](std::vector<Path>& values) {
    std::stable_sort(values.begin(), values.end(), [](const Path& a, const Path& b) { return a.score > b.score; });
    if (values.size() > 32) values.resize(32);
  };
  for (size_t start = 0; start < raw.size(); ++start) {
    prune(paths[start]);
    for (size_t stop = start + 1; stop <= raw.size(); ++stop) {
      const auto found = index.find(raw.substr(start, stop - start));
      if (found == index.end()) continue;
      for (const auto& before : paths[start]) {
        for (size_t i = 0; i < std::min<size_t>(16, found->second.size()); ++i) {
          const auto& entry = entries_[found->second[i]];
          const auto id = word_model_.Id(entry.word);
          const double score = before.score + word_model_.Score(before.previous2, before.previous, id) +
              0.08 * std::min(8, SelectedCount(entry.word));
          auto& target = paths[stop];
          const auto word = before.word + entry.word;
          auto duplicate = std::find_if(target.begin(), target.end(), [&](const Path& old) {
            return old.word == word && old.previous == id && old.previous2 == before.previous;
          });
          // Standalone dictionary matches and lexical endings need no adjacent n-gram.
          // Aspect particles are valid endings even when sparse model data backs off.
          const bool supported = before.word.empty() ||
              word_model_.Supports(before.previous2, before.previous, id) ||
              entry.word.size() > 3 || entry.word == "了" || entry.word == "着" || entry.word == "过";
          Path next{word, before.previous, id, score, supported};
          next.coherent = before.coherent && (before.word.empty() ||
              word_model_.Supports(before.previous2, before.previous, id));
          if (duplicate == target.end()) target.push_back(std::move(next));
          else if (duplicate->score < score) *duplicate = std::move(next);
          if (target.size() > 128) prune(target);
        }
      }
    }
  }
  prune(paths.back());
  std::vector<Candidate> result;
  for (const auto& path : paths.back()) {
    if (!path.supported || path.score < paths.back().front().score - 3.0) continue;
    Candidate candidate{path.word, {}, {}, raw, path.coherent};
    candidate.match_cost = path.coherent ? 0 : 3;
    candidate.sentence_path = true;
    AddCandidate(result, candidate, include_prefix && limit > 1 ? limit - 1 : limit);
  }
  if (include_prefix && limit > 1) {
    for (size_t covered = raw.size(); covered-- > 1;) {
      auto& prefixes = paths[covered];
      prune(prefixes);
      const auto found = std::find_if(prefixes.begin(), prefixes.end(), [](const auto& path) {
        return path.supported && !path.word.empty();
      });
      if (found == prefixes.end()) continue;
      AddCandidate(result, {found->word, raw.substr(covered), {}, raw, false}, limit);
      break;
    }
  }
  return result;
}

void Core::RecordSelection(const std::string& word) {
  if (!word.empty()) selected_[word] = std::min(20, SelectedCount(word) + 1);
}

void Core::MergeSelectionCount(const std::string& word, int count) {
  if (!word.empty() && count > 0) {
    selected_[word] = std::max(SelectedCount(word), std::min(20, count));
  }
}

int Core::SelectedCount(const std::string& word) const {
  const auto found = selected_.find(word);
  return found == selected_.end() ? 0 : found->second;
}

void Core::RecordPhrase(const std::string& code, const std::string& word) {
  if (code.size() < 4 ||
      (code.find_first_not_of("23456789") != std::string::npos &&
       code.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos) ||
      word.empty()) return;
  auto& learned = phrases_[code];
  learned.count = learned.word == word ? std::min(2, learned.count + 1) : 1;
  learned.word = word;
}

std::string Core::PreferredPhrase(const std::string& code) const {
  const auto found = phrases_.find(code);
  return found != phrases_.end() && found->second.count >= 1
             ? found->second.word : std::string{};
}

std::string Core::ExportLearning() const {
  std::string snapshot = "focus-learning-v1\n";
  std::map<std::string, int> ordered_selected(selected_.begin(), selected_.end());
  for (const auto& item : ordered_selected) {
    snapshot += "S\t" + item.first + "\t" + std::to_string(item.second) + "\n";
  }
  std::map<std::string, LearnedPhrase> ordered_phrases(phrases_.begin(), phrases_.end());
  for (const auto& item : ordered_phrases) {
    snapshot += "P\t" + item.first + "\t" + item.second.word + "\t" +
                std::to_string(item.second.count) + "\n";
  }
  return snapshot;
}

bool Core::ImportLearning(const std::string& snapshot) {
  std::istringstream source(snapshot);
  std::string line;
  if (!std::getline(source, line)) return false;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line != "focus-learning-v1") return false;
  auto selected = selected_;
  auto phrases = phrases_;
  while (std::getline(source, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    std::vector<std::string> fields;
    size_t start = 0;
    while (true) {
      const auto end = line.find('\t', start);
      fields.push_back(line.substr(start, end - start));
      if (end == std::string::npos) break;
      start = end + 1;
    }
    int count = 0;
    try {
      const auto& number = fields.back();
      size_t used = 0;
      count = std::stoi(number, &used);
      if (used != number.size() || count < 1 || count > 20) return false;
    } catch (...) { return false; }
    if (fields.size() == 3 && fields[0] == "S" && !fields[1].empty()) {
      selected[fields[1]] = std::max(selected[fields[1]], count);
    } else if (fields.size() == 4 && fields[0] == "P" &&
               !fields[1].empty() && !fields[2].empty() && count <= 2) {
      auto& learned = phrases[fields[1]];
      if (count >= learned.count) learned = {fields[2], count};
    } else {
      return false;
    }
  }
  selected_.swap(selected);
  phrases_.swap(phrases);
  return true;
}

bool Core::MergeDeviceLearning(const std::vector<std::string>& snapshots,
                               std::string* merged) {
  if (merged == nullptr) return false;
  Core combined;
  for (const auto& snapshot : snapshots) {
    Core device;
    if (!device.ImportLearning(snapshot)) return false;
    for (const auto& item : device.selected_) {
      combined.selected_[item.first] =
          std::min(20, combined.selected_[item.first] + item.second);
    }
    for (const auto& item : device.phrases_) {
      auto& current = combined.phrases_[item.first];
      if (item.second.count > current.count ||
          (item.second.count == current.count && item.second.word < current.word)) {
        current = item.second;
      }
    }
  }
  *merged = combined.ExportLearning();
  return true;
}

}  // namespace focus_core
