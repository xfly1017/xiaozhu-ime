#include "focus_core.h"

#include <chrono>
#include <fstream>
#include <iostream>

namespace {
std::string Hex(const std::string& value) {
  constexpr char digits[] = "0123456789abcdef";
  std::string result;
  for (unsigned char ch : value) {
    result.push_back(digits[ch >> 4]);
    result.push_back(digits[ch & 15]);
  }
  return result;
}
}

int main(int argc, char** argv) {
  if (argc < 5) {
    std::cerr << "usage: focus_core_probe <dict1> <dict2> <dict3> <code>...\n";
    return 2;
  }
  focus_core::Core core;
  const auto started = std::chrono::steady_clock::now();
  for (int index = 1; index <= 3; ++index) {
    std::ifstream source(argv[index], std::ios::binary);
    if (!source || !core.Load(source)) {
      std::cerr << "dictionary load failed: " << argv[index] << "\n";
      return 1;
    }
  }
  core.Prepare();
  if (const char* model_path = std::getenv("FOCUS_WORD_MODEL")) {
    std::ifstream model(model_path, std::ios::binary);
    if (!model || !core.LoadWordModel(model)) return 3;
  }
  if (const char* model_path = std::getenv("FOCUS_CONTEXT_MODEL")) {
    std::ifstream model(model_path, std::ios::binary);
    if (!model || !core.LoadContextModel(model)) return 3;
  }
  const auto ready = std::chrono::steady_clock::now();
  std::cerr << "load_ms=" <<
      std::chrono::duration_cast<std::chrono::milliseconds>(ready - started).count()
            << "\n";
  const bool preedit = argc > 4 && std::string(argv[4]) == "--preedit";
  const bool segments = argc > 4 && std::string(argv[4]) == "--segments";
  const bool details = argc > 4 && std::string(argv[4]) == "--details";
  std::string context;
  if (const char* hex = std::getenv("FOCUS_INPUT_CONTEXT_HEX")) {
    const std::string value(hex);
    if (value.size() % 2 != 0) return 4;
    for (size_t i = 0; i < value.size(); i += 2) {
      try { context.push_back(static_cast<char>(std::stoi(value.substr(i, 2), nullptr, 16))); }
      catch (...) { return 4; }
    }
  } else if (const char* value = std::getenv("FOCUS_INPUT_CONTEXT")) context = value;
  for (int index = preedit || segments || details ? 5 : 4; index < argc; ++index) {
    const auto began = std::chrono::steady_clock::now();
    const auto candidates = preedit || segments ? std::vector<focus_core::Candidate>{} :
        (std::getenv("FOCUS_FULL_KEYBOARD") ? core.CandidatesForMode(argv[index], 48, context, focus_core::InputMode::FullKeyboard) : core.Candidates(argv[index], 48, context));
    const auto ended = std::chrono::steady_clock::now();
    std::cout << argv[index];
    if (preedit) {
      const auto visible = core.DisplayPreedit(argv[index]);
      const auto finished = std::chrono::steady_clock::now();
      std::cout << '\t' << visible << '\n';
      std::cerr << argv[index] << " preedit_us=" <<
          std::chrono::duration_cast<std::chrono::microseconds>(finished - began).count()
                << "\n";
      continue;
    }
    if (segments) {
      const auto options = core.Segments(argv[index]);
      const auto finished = std::chrono::steady_clock::now();
      for (const auto& segment : options)
        std::cout << '\t' << segment.label << '=' << segment.replacement;
      std::cout << '\n';
      std::cerr << argv[index] << " segments_us=" <<
          std::chrono::duration_cast<std::chrono::microseconds>(finished - began).count()
                << "\n";
      continue;
    }
    if (details) {
      for (size_t i = 0; i < candidates.size() && i < 10; ++i) {
        const auto& candidate = candidates[i];
        std::cout << '\t' << Hex(candidate.word + '\0' + candidate.suffix +
                                  '\0' + candidate.label);
      }
      std::cout << '\n';
      std::cerr << argv[index] << " query_us=" <<
          std::chrono::duration_cast<std::chrono::microseconds>(ended - began).count() << '\n';
      continue;
    }
    for (size_t i = 0; i < candidates.size() && i < 10; ++i) {
      std::cout << '\t' << candidates[i].word;
    }
    std::cout << '\n';
    std::cerr << argv[index] << " query_ms=" <<
        std::chrono::duration_cast<std::chrono::milliseconds>(ended - began).count()
              << "\n";
  }
}
