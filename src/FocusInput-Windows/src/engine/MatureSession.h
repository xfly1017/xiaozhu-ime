#ifndef FOCUS_ENGINE_MATURE_SESSION_H_
#define FOCUS_ENGINE_MATURE_SESSION_H_
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "common/Result.h"

namespace focus {
struct MatureCandidate {
  std::wstring text;
  size_t end = 0;
  size_t native_index = 0;
  uint64_t generation = 0;
  bool mixed = false;
};

// MSVC owns this wrapper; all foreign objects stay behind the C ABI.
class MatureSession {
 public:
  static Result<std::unique_ptr<MatureSession>> Open(const std::wstring& runtime,
                                                    const std::wstring& assets,
                                                    const std::wstring& learning);
  ~MatureSession();
  MatureSession(const MatureSession&) = delete;
  MatureSession& operator=(const MatureSession&) = delete;
  Result<void> Type(const std::string& ascii);
  Result<void> Clear();
  Result<void> MoveCursor(size_t raw_position);
  Result<void> Backspace();
  Result<std::vector<MatureCandidate>> Candidates() const;
  Result<void> Select(const MatureCandidate& candidate);
  std::wstring Preedit() const;
  std::wstring Raw() const;
  size_t SelectedLength() const;
  size_t RawCursor() const;
  size_t PreeditCursor() const;
  bool Complete() const;
  bool Empty() const;
  Result<std::wstring> PrepareCommit() const;
  Result<void> AcknowledgeCommit(bool succeeded, bool learn);
  Result<void> Save();
 private:
  MatureSession();
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}
#endif
