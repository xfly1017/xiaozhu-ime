#include "focus_core.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

int wmain(int argc, wchar_t** argv) {
  if (argc < 2 || argc > 1001) return 2;
  std::vector<std::string> snapshots;
  snapshots.reserve(static_cast<size_t>(argc - 1));
  for (int i = 1; i < argc; ++i) {
    std::ifstream file(std::filesystem::path(argv[i]), std::ios::binary);
    if (!file) return 3;
    std::string content(std::istreambuf_iterator<char>{file}, {});
    if (content.size() > 65536) return 4;
    snapshots.push_back(std::move(content));
  }
  std::string merged;
  if (!focus_core::Core::MergeDeviceLearning(snapshots, &merged)) return 5;
  return std::fwrite(merged.data(), 1, merged.size(), stdout) == merged.size() ? 0 : 6;
}
