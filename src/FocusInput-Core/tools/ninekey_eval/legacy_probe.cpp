#include "focus_core.h"
#include <chrono>
#include <fstream>
#include <iostream>

std::string hex(const std::string& value) {
  const char* digits = "0123456789abcdef";
  std::string out;
  for (unsigned char c : value) { out += digits[c >> 4]; out += digits[c & 15]; }
  return out;
}
int main(int argc, char** argv) {
  if (argc != 5) return 2;
  focus_core::Core core;
  for (int i = 1; i <= 3; ++i) {
    std::ifstream stream(argv[i], std::ios::binary);
    if (!stream || !core.Load(stream)) return 3;
  }
  std::ifstream model(argv[4], std::ios::binary);
  if (!model || !core.LoadWordModel(model)) return 4;
  core.Prepare();
  std::string raw;
  while (std::getline(std::cin, raw)) {
    const auto start = std::chrono::steady_clock::now();
    const auto values = core.CandidatesForMode(raw, 48, "", focus_core::InputMode::NineKey);
    const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();
    std::cout << raw << '\t' << elapsed;
    for (const auto& value : values)
      std::cout << '\t' << hex(value.word) << ':' << value.suffix;
    std::cout << '\n';
  }
}
