#include <cstdio>
#include <cstring>
#include "pinyinime.h"

int main(int argc, char** argv) {
  if (argc < 4 || !ime_pinyin::im_open_decoder(argv[1], argv[2])) return 1;
  for (int i = 3; i < argc; ++i) {
    ime_pinyin::im_reset_search();
    for (size_t n = 1; n <= std::strlen(argv[i]); ++n) {
      size_t count = ime_pinyin::im_search(argv[i], n);
      std::printf("%.*s", static_cast<int>(n), argv[i]);
      for (size_t j = 0; j < count && j < 3; ++j) {
        ime_pinyin::char16 output[128] = {};
        if (!ime_pinyin::im_get_candidate(j, output, 128)) continue;
        std::printf("\t");
        for (size_t k = 0; output[k]; ++k) std::printf("%04x", output[k]);
      }
      std::printf("\n");
    }
  }
  ime_pinyin::im_close_decoder();
  return 0;
}
