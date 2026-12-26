#ifndef FOCUS_INPUT_CORE_H_
#define FOCUS_INPUT_CORE_H_

#include <cstddef>
#include <cstdint>
#include <chrono>
#include <functional>
#include <istream>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#include "word_language_model.h"

namespace focus_core {

enum class InputMode { FullKeyboard, NineKey };

struct Candidate {
  std::string word;
  std::string suffix;
  std::string label;
  std::string decoded_spelling;
  bool supported_completion = false;
  // 0: exact/supported; 1: abbreviation; 2: completion; 3: weak composition.
  int match_cost = 0;
  // A complete word-decoder path keeps its relative language-model order.
  bool sentence_path = false;
};

struct KnowledgeEntry {
  std::string word;
  std::string code;
};

struct SegmentOption {
  std::string label;
  std::string replacement;
};

struct Entry {
  std::string word;
  std::string pinyin;
  std::string compact;
  std::string t9;
  std::vector<std::string> syllables;
  int weight = 0;
};

// This module owns candidate and learning rules. Platform adapters own files,
// input events, threading, and account transport.
class Core {
 public:
  bool Load(std::istream& source);
  bool LoadContextModel(std::istream& source);
  bool LoadWordModel(std::istream& source) { return word_model_.Load(source); }
  void Prepare();
  std::vector<Candidate> CandidatesForMode(const std::string& raw, size_t limit,
      const std::string& context, InputMode mode) const;
  std::vector<Candidate> Candidates(const std::string& raw,
                                    size_t limit = 48) const;
  std::vector<Candidate> Candidates(const std::string& raw, size_t limit,
                                    const std::string& context,
                                    bool characters = false) const;
  std::vector<Candidate> CharacterCandidates(const std::string& raw,
                                             size_t limit = 512) const;
  bool RecordCorrection(const std::string& before, const std::string& after,
                         const std::string& word);
  bool RecordFallbackCorrection(const std::string& code, const std::string& word);
  std::string ExportCorrections() const;
  bool ImportCorrections(const std::string& snapshot);
  void RecordCandidateChoice(const std::string& raw, const std::string& chosen,
                             const std::vector<std::string>& skipped_visible);
  std::string ExportCandidateFeedback() const;
  bool ImportCandidateFeedback(const std::string& snapshot);
  std::string DisplayPreedit(const std::string& raw) const;
  std::vector<SegmentOption> Segments(const std::string& raw) const;
  void SetKnowledge(std::vector<KnowledgeEntry> entries);
  void RecordSelection(const std::string& word);
  void RecordPhrase(const std::string& code, const std::string& word);
  int SelectedCount(const std::string& word) const;
  std::string PreferredPhrase(const std::string& code) const;
  const std::unordered_map<std::string, int>& SelectionCounts() const {
    return selected_;
  }
  void MergeSelectionCount(const std::string& word, int count);
  // Versioned UTF-8 snapshot for platform storage and future account sync.
  std::string ExportLearning() const;
  bool ImportLearning(const std::string& snapshot);
  // Call with one latest local snapshot per device. Counts add across devices.
  static bool MergeDeviceLearning(const std::vector<std::string>& snapshots,
                                  std::string* merged);

 private:
  std::vector<Candidate> BaseCandidates(const std::string& raw, size_t limit) const;
  std::vector<Candidate> ArrangeCandidates(const std::string& raw,
      const std::vector<Candidate>& values, size_t limit) const;
  void AddCorrections(const std::string& raw, const std::string& context,
                       std::vector<Candidate>* values) const;
  void AddFallbackCorrections(const std::string& raw, const std::string& context,
                              std::vector<Candidate>* values) const;
  bool IsSyllableSequence(const std::string& spelling) const;
  std::map<std::pair<std::string, std::string>, int> corrections_;
  std::map<std::pair<std::string, std::string>, int> candidate_feedback_;
  struct Abbreviation {
    size_t entry_index;
    std::string initials;
  };
  struct LearnedPhrase {
    std::string word;
    int count = 0;
  };
  struct PathWord {
    size_t entry_index;
    size_t input_begin;
    size_t input_end;
  };
  std::vector<size_t> QueryRaw(const std::string& raw, size_t limit) const;
  std::vector<Candidate> Abbreviations(const std::string& raw,
                                       size_t limit) const;
  std::vector<Candidate> PrefixPhrases(const std::string& raw,
                                       size_t limit) const;
  std::vector<Candidate> DelimitedPhrases(const std::string& raw,
                                          size_t limit) const;
  std::vector<PathWord> BestT9Words(const std::string& digits) const;
  std::vector<Candidate> SentenceCandidates(const std::string& raw,
                                            size_t limit) const;
  std::vector<Candidate> WordCandidates(const std::string& raw, size_t limit,
                                        const std::string& context,
                                        bool include_prefix = false) const;
  bool MatchesLearnedSpelling(const std::string& word,
                              const std::string& spelling) const;
  void AddCandidate(std::vector<Candidate>& out,
                    const Candidate& item, size_t limit) const;

  std::vector<Entry> entries_;
  std::unordered_map<std::string, std::vector<size_t>> exact_;
  std::unordered_map<std::string, std::vector<size_t>> exact_t9_;
  std::unordered_map<std::string, std::vector<std::string>> character_readings_;
  std::vector<size_t> t9_order_;
  std::unordered_map<std::string, std::vector<size_t>> first_syllable_;
  std::unordered_map<std::string, std::vector<size_t>> short_prefix_;
  std::unordered_map<char, std::vector<Abbreviation>> abbreviations_;
  std::unordered_map<std::string, std::vector<Abbreviation>> two_key_;
  std::vector<std::string> syllables_;
  std::set<std::string> character_bigrams_;
  std::set<std::string> contextual_bigrams_;
  std::unordered_map<std::string, int> context_trigrams_;
  WordLanguageModel word_model_;
  std::unordered_map<std::string, int> selected_;
  std::unordered_map<std::string, LearnedPhrase> phrases_;
  std::vector<KnowledgeEntry> knowledge_;
  bool prepared_ = false;
};

// One tracker per composition session; never put editing state in a shared Core.
class CorrectionTracker {
 public:
  void Backspace(const std::string& before, const std::string& after);
  bool Confirm(Core& core, const std::string& code, const std::string& word);
  void Reset() { before_.clear(); }
 private:
  std::string before_;
  std::chrono::steady_clock::time_point edited_{};
};

}  // namespace focus_core

#endif
