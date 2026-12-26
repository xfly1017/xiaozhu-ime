#include <unordered_set>
#include "focus_core.h"
#include "english_terms.h"

#include <algorithm>
#include <sstream>

namespace focus_core {
namespace {
bool Letters(const std::string& value) {
  return !value.empty() && value.size() <= 64 &&
      value.find_first_not_of("abcdefghijklmnopqrstuvwxyz") == std::string::npos;
}
bool SingleCharacter(const std::string& text) {
  if (text.empty()) return false;
  size_t count = 0;
  for (unsigned char ch : text) if ((ch & 0xc0) != 0x80) ++count;
  return count == 1 && static_cast<unsigned char>(text[0]) >= 0xe0;
}
bool OneEdit(const std::string& a, const std::string& b) {
  if (a == b || a.size() > b.size() + 1 || b.size() > a.size() + 1) return false;
  size_t start = 0;
  while (start < a.size() && start < b.size() && a[start] == b[start]) ++start;
  if (a.size() == b.size()) {
    if (a.substr(start + 1) == b.substr(start + 1)) return true;
    return start + 1 < a.size() && a[start] == b[start + 1] &&
        a[start + 1] == b[start] && a.substr(start + 2) == b.substr(start + 2);
  }
  return a.size() > b.size() ? a.substr(start + 1) == b.substr(start)
                            : a.substr(start) == b.substr(start + 1);
}
}  // namespace

std::vector<Candidate> Core::Candidates(const std::string& raw, size_t limit) const {
  return Candidates(raw, limit, {});
}

std::vector<Candidate> Core::CandidatesForMode(const std::string& raw, size_t limit,
    const std::string& context, InputMode mode) const {
  if (mode == InputMode::NineKey) {
    // Confirmed letter syllables and pending nine-key codes are separate parts.
    size_t start = 0;
    while (start < raw.size()) {
      auto end = raw.find('\'', start);
      if (end == std::string::npos) end = raw.size();
      const auto part = raw.substr(start, end - start);
      if (part.find_first_of("23456789") != std::string::npos &&
          part.find_first_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos)
        return {};
      start = end + 1;
    }
    return Candidates(raw, limit, context);
  }
  if (raw.empty() || raw.size() > 64 || limit == 0) return {};
  if (raw.front() == '=' || raw.find_first_of("+-*/()") != std::string::npos)
    return Candidates(raw, limit, context);
  const auto digit = raw.find_first_of("0123456789");
  if (digit == std::string::npos) {
    auto normal = Candidates(raw, limit, context);
    std::vector<Candidate> mixed;
    for (const char* value : kEnglishTerms) {
      const std::string term(value);
      if (raw.compare(0, term.size(), term) != 0) continue;
      if (raw == term) { AddCandidate(mixed, {term, {}}, limit); continue; }
      for (const auto& tail : CandidatesForMode(raw.substr(term.size()), limit, context + term, mode)) {
        Candidate candidate{term + tail.word, tail.suffix};
        if (!tail.label.empty()) candidate.label = term + tail.label;
        AddCandidate(mixed, candidate, limit);
      }
      AddCandidate(mixed, {term, raw.substr(term.size())}, limit);
    }
    for (const auto& candidate : normal) AddCandidate(mixed, candidate, limit);
    return mixed;
  }
  if (raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.'") != std::string::npos)
    return {};
  if (digit == 0) {
    const auto end = raw.find_first_not_of("0123456789.");
    if (end == std::string::npos) return {{raw, {}}};
    const auto number = raw.substr(0, end);
    auto result = CandidatesForMode(raw.substr(end), limit, context, mode);
    for (auto& candidate : result) {
      candidate.word = number + candidate.word;
      if (!candidate.label.empty()) candidate.label = number + candidate.label;
    }
    AddCandidate(result, {number, raw.substr(end)}, limit);
    return result;
  }
  auto heads = CandidatesForMode(raw.substr(0, digit), limit, context, mode);
  std::vector<Candidate> result;
  for (auto head : heads) {
    if (!head.suffix.empty()) {
      head.suffix += raw.substr(digit);
      AddCandidate(result, head, limit);
      continue;
    }
    const auto tails = CandidatesForMode(raw.substr(digit), limit, context + head.word, mode);
    for (const auto& tail : tails) {
      Candidate joined{head.word + tail.word, tail.suffix};
      joined.match_cost = std::max(head.match_cost, tail.match_cost);
      AddCandidate(result, joined, limit);
    }
    // Selecting only the converted prefix remains undoable by the platform.
    head.suffix = raw.substr(digit);
    AddCandidate(result, head, limit);
  }
  return result;
}

std::vector<Candidate> Core::CharacterCandidates(const std::string& raw,
                                                  size_t limit) const {
  if (!prepared_ || raw.empty() || raw.size() > 64 || limit == 0) return {};
  const bool digits = raw.find_first_not_of("23456789") == std::string::npos;
  const auto boundary = raw.find('\'');
  std::vector<std::string> heads;
  for (const auto& syllable : syllables_) {
    std::string code = syllable;
    if (digits) {
      constexpr char mapping[] = "22233344455566677778889999";
      for (char& ch : code) ch = mapping[ch - 'a'];
    }
    if (raw.compare(0, code.size(), code) != 0 ||
        boundary != std::string::npos && boundary != code.size()) continue;
    if (std::find(heads.begin(), heads.end(), code) == heads.end()) heads.push_back(code);
  }
  std::sort(heads.begin(), heads.end(), [](const auto& a, const auto& b) {
    return a.size() != b.size() ? a.size() > b.size() : a < b;
  });
  std::vector<Candidate> result;
  for (const auto& head : heads) {
    // Other parses remain available through the explicit syllable selector.
    if (!digits && boundary == std::string::npos && head.size() != heads.front().size()) continue;
    const auto& index = digits ? exact_t9_ : exact_;
    const auto found = index.find(head);
    if (found == index.end()) continue;
    const auto suffix = raw.substr(head.size() + (boundary == head.size() ? 1 : 0));
    for (size_t id : found->second) {
      if (SingleCharacter(entries_[id].word))
        AddCandidate(result, {entries_[id].word, suffix}, std::min<size_t>(512, limit));
    }
  }
  return result;
}

std::vector<Candidate> Core::ArrangeCandidates(const std::string& raw,
    const std::vector<Candidate>& values, size_t limit) const {
    auto ranked = values;
  auto compact_code = [](const std::string& text) {
    std::string result;
    for (unsigned char c : text) {
      if (c == ' ' || c == '\'') continue;
      result.push_back(static_cast<char>(c));
    }
    return result;
  };
  const auto code = compact_code(raw);
  ranked.erase(std::remove_if(ranked.begin(), ranked.end(), [&](const auto& item) {
    return compact_code(item.word) == code;
  }), ranked.end());
    auto penalty = [&](const Candidate& candidate) {
      const auto found = candidate_feedback_.find({raw, candidate.word});
      return found == candidate_feedback_.end() ? 0 : found->second / 3;
    };
    std::stable_sort(ranked.begin(), ranked.end(), [&](const auto& a, const auto& b) {
      if (penalty(a) != penalty(b)) return penalty(a) < penalty(b);
      if (a.sentence_path && b.sentence_path) return false;
      if (a.sentence_path != b.sentence_path) return a.sentence_path;
      return a.match_cost < b.match_cost;
    });
  for (size_t prefix = 0; prefix < ranked.size(); ++prefix) {
    const auto& head = ranked[prefix];
    if (head.suffix.empty() || head.decoded_spelling.empty()) continue;
    for (size_t full = prefix + 1; full < ranked.size(); ++full) {
      const auto& candidate = ranked[full];
      const bool confirmed = SelectedCount(candidate.word) > 0 &&
          MatchesLearnedSpelling(candidate.word, head.decoded_spelling);
      if ((!candidate.supported_completion && !confirmed) || !candidate.suffix.empty() ||
          (!confirmed && candidate.decoded_spelling != head.decoded_spelling) ||
          candidate.word.size() <= head.word.size() ||
          candidate.word.compare(0, head.word.size(), head.word) != 0 ||
          penalty(candidate) > penalty(head)) continue;
      std::rotate(ranked.begin() + prefix, ranked.begin() + full, ranked.begin() + full + 1);
      ++prefix;
      break;
    }
  }
  std::vector<Candidate> result;
  std::unordered_set<std::string> seen_words;
  auto append = [&](const Candidate& item) {
    if (result.size() < limit && seen_words.insert(item.word).second)
      result.push_back(item);
  };
  size_t phrases = 0;
  // Single-character full readings remain in their natural rank (e.g. cheng).
    for (const auto& value : ranked) {
    if (SingleCharacter(value.word) && value.suffix.empty()) {
      append(value);
    } else if (phrases < 6) {
      append(value);
      ++phrases;
    }
  }
  // Keep one short-word choice when complete sentences fill the phrase slots.
  auto partial = std::find_if(values.begin(), values.end(), [](const auto& value) {
    return !value.suffix.empty() && !SingleCharacter(value.word) &&
        value.label.find("〔纠错〕") == std::string::npos;
  });
  const bool digits = !raw.empty() && raw.find_first_not_of("23456789") == std::string::npos;
  const auto& prefix_index = digits ? exact_t9_ : exact_;
  for (auto it = values.begin(); it != values.end(); ++it) {
    if (it->suffix.empty() || SingleCharacter(it->word) || it->suffix.size() >= raw.size() ||
        it->label.find("〔纠错〕") != std::string::npos) continue;
    const auto head = prefix_index.find(raw.substr(0, raw.size() - it->suffix.size()));
    if (head != prefix_index.end() && std::any_of(head->second.begin(), head->second.end(),
        [&](size_t id) { return entries_[id].word == it->word; })) {
      partial = it;
      break;
    }
  }
  if (partial == values.end()) partial = std::find_if(values.begin(), values.end(), [](const auto& value) {
    return !value.suffix.empty() && !SingleCharacter(value.word);
  });
  if (partial != values.end() && limit >= 6 && phrases == 6 &&
      std::none_of(result.begin(), result.end(), [&](const auto& value) {
        return value.word == partial->word && value.suffix == partial->suffix;
      })) {
    const auto last = std::find_if(result.rbegin(), result.rend(), [](const auto& value) {
      return !SingleCharacter(value.word);
    });
    if (last != result.rend()) *last = *partial;
  }
  const auto characters = CharacterCandidates(raw, 512);
  for (const auto& character : characters) append(character);
  return result;
}

void Core::RecordCandidateChoice(const std::string& raw, const std::string& chosen,
                                const std::vector<std::string>& skipped_visible) {
  if (raw.empty() || raw.size() > 64 || chosen.empty() || chosen.size() > 1024 ||
      raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz23456789'") != std::string::npos) return;
  candidate_feedback_.erase({raw, chosen});
  std::set<std::string> seen;
  for (const auto& word : skipped_visible) {
    if (word.empty() || word == chosen || word.size() > 1024 ||
        word.find_first_of("\t\r\n") != std::string::npos || !seen.insert(word).second) continue;
    const auto key = std::make_pair(raw, word);
    if (candidate_feedback_.size() >= 2048 && !candidate_feedback_.count(key)) continue;
    auto& count = candidate_feedback_[key]; count = std::min(12, count + 1);
  }
}

std::string Core::ExportCandidateFeedback() const {
  std::string result="focus-candidate-feedback-v1\n";
  for(const auto& item:candidate_feedback_)
    result+=item.first.first+'\t'+item.first.second+'\t'+std::to_string(item.second)+'\n';
  return result;
}

bool Core::ImportCandidateFeedback(const std::string& snapshot) {
  if(snapshot.size()>262144) return false;
  std::istringstream input(snapshot); std::string line;
  if(!std::getline(input,line)) return false;
  if(!line.empty() && line.back()=='\r') line.pop_back();
  if(line!="focus-candidate-feedback-v1") return false;
  decltype(candidate_feedback_) parsed;
  while(std::getline(input,line)) {
    if(!line.empty() && line.back()=='\r') line.pop_back();
    if(line.empty()) continue;
    const auto first=line.find('\t'), second=line.find('\t',first==std::string::npos?0:first+1);
    if(first==std::string::npos || second==std::string::npos) return false;
    const auto raw=line.substr(0,first), word=line.substr(first+1,second-first-1), number=line.substr(second+1);
    if(raw.empty() || raw.size()>64 || raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz23456789'")!=std::string::npos ||
       word.empty() || word.size()>1024 || number.empty() || number.size()>2 || number.find_first_not_of("0123456789")!=std::string::npos) return false;
    const int count=std::stoi(number);
    if(count<1 || count>12 || parsed.size()>=2048) return false;
    parsed[{raw,word}]=count;
  }
  candidate_feedback_.swap(parsed); return true;
}

bool Core::IsSyllableSequence(const std::string& spelling) const {
  if (spelling.empty()) return true;
  std::vector<bool> valid(spelling.size() + 1, false);
  valid[0] = true;
  for (size_t start = 0; start < spelling.size(); ++start) {
    if (!valid[start]) continue;
    for (size_t length = 1; length <= 6 && start + length <= spelling.size(); ++length)
      if (std::binary_search(syllables_.begin(), syllables_.end(), spelling.substr(start, length)))
        valid[start + length] = true;
  }
  return valid.back();
}

bool Core::RecordCorrection(const std::string& before, const std::string& after,
                             const std::string& word) {
  if (!Letters(before) || !Letters(after) || !OneEdit(before, after) ||
      !MatchesLearnedSpelling(word, after)) return false;
  size_t prefix = 0;
  while (prefix < before.size() && prefix < after.size() && before[prefix] == after[prefix]) ++prefix;
  size_t tail = 0;
  while (tail < before.size() - prefix && tail < after.size() - prefix &&
         before[before.size() - tail - 1] == after[after.size() - tail - 1]) ++tail;
  // Expand the changed letters to one complete, validated syllable.
  for (size_t start = prefix + 1; start-- > 0;) {
    if (!IsSyllableSequence(after.substr(0, start))) continue;
    for (const auto& syllable : syllables_) {
      const size_t end = start + syllable.size();
      if (end < after.size() - tail || end > after.size() ||
          after.compare(start, syllable.size(), syllable) != 0 ||
          !IsSyllableSequence(after.substr(end))) continue;
      const size_t unchanged = after.size() - end;
      if (before.size() < start + unchanged) continue;
      const auto wrong = before.substr(start, before.size() - start - unchanged);
      // Only an adjacent transposition can confirm a valid-to-valid syllable edit.
      bool transposition = false;
      if (wrong.size() == syllable.size()) {
        for (size_t at = 0; at + 1 < wrong.size(); ++at) {
          auto swapped = wrong;
          std::swap(swapped[at], swapped[at + 1]);
          if (swapped == syllable && wrong != syllable) transposition = true;
        }
      }
      if (!Letters(wrong) || wrong.size() > 7 ||
          (std::binary_search(syllables_.begin(), syllables_.end(), wrong) && !transposition) ||
          !OneEdit(wrong, syllable)) continue;
      const auto key = std::make_pair(wrong, syllable);
      if (corrections_.size() >= 512 && corrections_.find(key) == corrections_.end()) return false;
      auto& count = corrections_[key];
      count = std::min(100, count + 1);
      return true;
    }
  }
  return false;
}

void Core::AddFallbackCorrections(const std::string& raw, const std::string& context,
                                 std::vector<Candidate>* values) const {
  if (!prepared_ || !Letters(raw) || raw.size() < 4 ||
      raw.size() > 64 || exact_.find(raw) != exact_.end()) return;
  struct Match { std::string spelling; int weight; int edits; };
  std::vector<Match> matches;
  std::vector<Candidate> continuations;
  size_t continuation_attempts = 0;
  const bool invalid_spelling = !IsSyllableSequence(raw);
  std::unordered_set<std::string> seen;
  auto consider = [&](const std::string& spelling, int edits) {
    if (spelling == raw) return;
    if (edits > 1 && !IsSyllableSequence(spelling)) return;
    if (!seen.insert(spelling).second) return;
    const auto found = exact_.find(spelling);
    if (found == exact_.end()) {
      if (word_model_.ready()) {
        if (continuation_attempts++ >= (invalid_spelling ? 24 : 2)) return;
        for (const auto& candidate : WordCandidates(spelling, 3, context, true)) {
          const size_t covered = spelling.size() - candidate.suffix.size();
          const auto prefix = spelling.substr(0, covered);
          size_t tail = 0;
          while (tail < raw.size() && tail < spelling.size() &&
                 raw[raw.size() - tail - 1] == spelling[spelling.size() - tail - 1]) ++tail;
          if (covered < spelling.size() - tail) continue;
          const size_t original_covered = covered + raw.size() - spelling.size();
          if (prefix == raw.substr(0, covered) ||
              !MatchesLearnedSpelling(candidate.word, prefix)) continue;
          AddCandidate(continuations,
              {candidate.word, raw.substr(original_covered), candidate.word + "〔纠错〕",
               spelling, candidate.supported_completion}, invalid_spelling ? 12 : 3);
        }
        return;
      }
      for (size_t end = spelling.size(); end-- > 4;) {
        size_t unchanged_tail = 0;
        while (unchanged_tail < raw.size() && unchanged_tail < spelling.size() &&
               raw[raw.size() - unchanged_tail - 1] == spelling[spelling.size() - unchanged_tail - 1])
          ++unchanged_tail;
        if (end < spelling.size() - unchanged_tail) continue;
        const auto prefix = spelling.substr(0, end);
        if (prefix == raw.substr(0, end)) continue;
        const auto head = exact_.find(prefix);
        if (head == exact_.end()) continue;
        if (continuation_attempts++ >= 2) return;
        const auto paths = word_model_.ready() ? WordCandidates(spelling, 3, context)
                                               : BaseCandidates(spelling, 6);
        for (const auto& candidate : paths) {
          if (!candidate.suffix.empty() ||
              !MatchesLearnedSpelling(candidate.word, spelling)) continue;
          AddCandidate(continuations, {candidate.word, {}, candidate.word + "〔纠错〕"}, 2);
        }
        for (const auto id : head->second) {
          const auto& word = entries_[id].word;
          const auto original_end = end + raw.size() - spelling.size();
          AddCandidate(continuations, {word, raw.substr(original_end), word + "〔纠错〕"}, 3);
        }
        return;
      }
      return;
    }
    int weight = 0;
    for (const auto id : found->second) weight = std::max(weight, entries_[id].weight);
    matches.push_back({spelling, weight, edits});
  };
  // Only the common transpositions are tried before personal learning.
  // At most one lookup per adjacent pair, with no recursive search.
  auto syllable_count = [&](const std::string& spelling) {
    const size_t unreachable = spelling.size() + 1;
    std::vector<size_t> counts(spelling.size() + 1, unreachable);
    counts[0] = 0;
    for (size_t start = 0; start < spelling.size(); ++start) {
      if (counts[start] == unreachable) continue;
      for (size_t length = 1; length <= 6 && start + length <= spelling.size(); ++length) {
        if (std::binary_search(syllables_.begin(), syllables_.end(),
                               spelling.substr(start, length)))
          counts[start + length] = std::min(counts[start + length], counts[start] + 1);
      }
    }
    return counts.back();
  };
  const auto original_syllables = syllable_count(raw);
  for (size_t at = 0; at + 1 < raw.size(); ++at) {
    const auto pair = raw.substr(at, 2);
    if (!invalid_spelling && pair != "ne" && pair != "en" && pair != "uo" && pair != "ou") continue;
    auto spelling = raw;
    std::swap(spelling[at], spelling[at + 1]);
    // A typo repair may join yu/o into you, but must not fragment a valid you.
    if (syllable_count(spelling) > original_syllables) continue;
    const bool common = pair == "ne" || pair == "en" || pair == "uo" || pair == "ou";
    consider(spelling, common ? 1 : 2);
  }
  // General one-edit recovery is restricted to invalid spelling, so valid
  // pinyin and English-like sequences cannot silently replace normal readings.
  if (invalid_spelling) {
    for (size_t at = 0; at < raw.size(); ++at)
      consider(raw.substr(0, at) + raw.substr(at + 1), 2);
    for (size_t at = 0; at <= raw.size(); ++at) {
      for (char letter = 'a'; letter <= 'z'; ++letter) {
        consider(raw.substr(0, at) + letter + raw.substr(at), 2);
        if (at < raw.size() && raw[at] != letter)
          consider(raw.substr(0, at) + letter + raw.substr(at + 1), 2);
      }
    }
  }
  std::stable_sort(matches.begin(), matches.end(), [](const auto& a, const auto& b) {
    return a.edits != b.edits ? a.edits < b.edits : a.weight > b.weight;
  });
  std::vector<Candidate> corrected;
  for (size_t i = 0; i < std::min<size_t>(3, matches.size()); ++i) {
    const auto& spelling = matches[i].spelling;
    const auto found = exact_.find(spelling);
    for (const auto id : found->second) {
      const auto& word = entries_[id].word;
      AddCandidate(corrected, {word, {}, word + "〔纠错〕", spelling, true}, 2);
    }
  }
  for (const auto& candidate : continuations)
    AddCandidate(corrected, candidate, invalid_spelling ? 12 : 3);
  // A legal syllable split may still hide a common typo (mei yu o / mei you).
  // Preserve its normal prefix candidates and offer correction after them.
  const bool reliable_normal = std::any_of(values->begin(), values->end(), [](const auto& value) {
    return value.suffix.empty() && value.supported_completion;
  });
  for (auto& candidate : corrected) candidate.sentence_path = candidate.suffix.empty();
  const size_t insert = IsSyllableSequence(raw) && reliable_normal ? std::min<size_t>(3, values->size()) : 0;
  values->insert(values->begin() + insert, corrected.begin(), corrected.end());
}

bool Core::RecordFallbackCorrection(const std::string& code, const std::string& word) {
  std::vector<Candidate> offered;
  AddFallbackCorrections(code, "selected-prefix", &offered);
  if (std::none_of(offered.begin(), offered.end(), [&](const auto& c) {
        return c.word == word;
      })) return false;
  for (const auto& entry : entries_) {
    if (entry.word != word || !OneEdit(code, entry.compact)) continue;
    return RecordCorrection(code, entry.compact, word);
  }
  return false;
}

void Core::AddCorrections(const std::string& raw, const std::string& context,
                           std::vector<Candidate>* values) const {
  if (!Letters(raw)) return;
  std::vector<Candidate> corrected;
  size_t attempts = 0;
  for (const auto& item : corrections_) {
    if (item.second < 3) continue;
    int competitors = 0;
    for (const auto& other : corrections_)
      if (other.first.first == item.first.first && other.first.second != item.first.second)
        competitors += other.second;
    if (item.second < 3 * competitors) continue;
    const auto& wrong = item.first.first;
    const auto& right = item.first.second;
    // Reuse a confirmed adjacent transposition across syllables, but never
    // rewrite a valid spelling or an exact dictionary code.
    if (wrong.size() == right.size() && exact_.find(raw) == exact_.end() &&
        !IsSyllableSequence(raw)) {
      size_t diff = 0;
      while (diff < wrong.size() && wrong[diff] == right[diff]) ++diff;
      if (diff + 1 < wrong.size() && wrong[diff] == right[diff + 1] &&
          wrong[diff + 1] == right[diff] &&
          wrong.substr(diff + 2) == right.substr(diff + 2)) {
        const auto pair = wrong.substr(diff, 2);
        for (size_t pos = raw.find(pair); pos != std::string::npos && attempts < 8;
             pos = raw.find(pair, pos + 1)) {
          ++attempts;
          auto spelling = raw;
          std::swap(spelling[pos], spelling[pos + 1]);
          const auto found = exact_.find(spelling);
          if (found == exact_.end()) continue;
          for (const auto id : found->second) {
            const auto& word = entries_[id].word;
            AddCandidate(corrected, {word, {}, word + "〔纠错〕", spelling, true}, 3);
          }
        }
      }
    }
    for (size_t at = raw.find(wrong); at != std::string::npos; at = raw.find(wrong, at + 1)) {
      if (!IsSyllableSequence(raw.substr(0, at)) ||
          !IsSyllableSequence(raw.substr(at + wrong.size()))) continue;
      if (++attempts > 8) break;
      const auto spelling = raw.substr(0, at) + item.first.second + raw.substr(at + wrong.size());
      const auto candidates = word_model_.ready() ? WordCandidates(spelling, 3, context, true)
                                                 : BaseCandidates(spelling, 6);
      for (const auto& candidate : candidates) {
        const auto covered = spelling.size() - candidate.suffix.size();
        if (covered < at + item.first.second.size() ||
            !MatchesLearnedSpelling(candidate.word, spelling.substr(0, covered))) continue;
        AddCandidate(corrected, {candidate.word, candidate.suffix, candidate.word + "〔纠错〕",
                                spelling, candidate.supported_completion, 0,
                                candidate.sentence_path}, 3);
      }
    }
    if (attempts > 8) break;
  }
  // Exact dictionary words retain precedence; weak split paths do not block correction.
  const auto exact = exact_.find(raw);
  const bool reliable = exact != exact_.end();
  if (!reliable && !IsSyllableSequence(raw) && !corrected.empty()) {
    values->erase(std::remove_if(values->begin(), values->end(), [&](const auto& value) {
      return value.suffix.empty() && !SingleCharacter(value.word) &&
          MatchesLearnedSpelling(value.word, raw) &&
          std::none_of(corrected.begin(), corrected.end(), [&](const auto& fixed) {
            return fixed.word == value.word;
          });
    }), values->end());
  }
  const size_t insert = reliable ? std::min<size_t>(3, values->size()) : 0;
  for (auto it = corrected.rbegin(); it != corrected.rend(); ++it) {
    values->erase(std::remove_if(values->begin(), values->end(),
        [&](const auto& v) { return v.word == it->word; }), values->end());
    values->insert(values->begin() + std::min(insert, values->size()), *it);
  }
}

std::string Core::ExportCorrections() const {
  std::string result = "focus-corrections-v1\n";
  for (const auto& item : corrections_)
    result += item.first.first + '\t' + item.first.second + '\t' + std::to_string(item.second) + '\n';
  return result;
}

bool Core::ImportCorrections(const std::string& snapshot) {
  if (snapshot.size() > 32768) return false;
  std::istringstream source(snapshot);
  std::string line;
  if (!std::getline(source, line)) return false;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line != "focus-corrections-v1") return false;
  auto parsed = corrections_;
  while (std::getline(source, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty()) continue;
    const auto first = line.find('\t'), second = line.find('\t', first == std::string::npos ? 0 : first + 1);
    if (first == std::string::npos || second == std::string::npos) return false;
    const auto wrong = line.substr(0, first), right = line.substr(first + 1, second - first - 1);
    const auto number = line.substr(second + 1);
    if (!Letters(wrong) || !Letters(right) || wrong.size() > 7 || right.size() > 6 ||
        !OneEdit(wrong, right) || number.empty() || number.size() > 3 ||
        number.find_first_not_of("0123456789") != std::string::npos) return false;
    const int count = std::stoi(number);
    if (count < 1 || count > 100) return false;
    const auto key = std::make_pair(wrong, right);
    parsed[key] = std::max(parsed[key], count);
    if (parsed.size() > 512) return false;
  }
  corrections_ = std::move(parsed);
  return true;
}

void CorrectionTracker::Backspace(const std::string& before, const std::string& after) {
  if (!Letters(before) || after.empty() || before.size() != after.size() + 1 ||
      before.compare(0, after.size(), after) != 0) { Reset(); return; }
  const auto now = std::chrono::steady_clock::now();
  if (before_.empty() || now - edited_ > std::chrono::seconds(30)) before_ = before;
  edited_ = now;
}

bool CorrectionTracker::Confirm(Core& core, const std::string& code, const std::string& word) {
  const auto before = std::move(before_);
  Reset();
  return !before.empty() && std::chrono::steady_clock::now() - edited_ <= std::chrono::seconds(30) &&
      core.RecordCorrection(before, code, word);
}
}  // namespace focus_core
