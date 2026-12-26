// Experimental general edits over canonical syllables; no phrase-specific data.
void addEditSyllables(PinyinMap &map) {
    std::unordered_set<std::string> seen;
    for (const auto &item : getPinyinMapV2()) {
        if (item.flags() || item.final() == PinyinFinal::Zero) {
            continue;
        }
        const auto &correct = item.pinyin();
        auto add = [&](const std::string &typed, PinyinFuzzyFlag type) {
            if (typed.empty() || typed == correct) {
                return;
            }
            if (type == PinyinFuzzyFlag::EditMissing && typed.size() == 1 &&
                std::string("aeiouv").find(typed[0]) == std::string::npos) {
                return;
            }
            auto key = typed;
            key.push_back('\0');
            key.push_back(static_cast<char>(item.initial()));
            key.push_back(static_cast<char>(item.final()));
            key += std::to_string(static_cast<int>(type));
            if (seen.insert(key).second) {
                map.insert(PinyinEntry(typed.c_str(), item.initial(), item.final(),
                                      PinyinFuzzyFlags{PinyinFuzzyFlag::Correction, type}));
            }
        };
        for (size_t i = 0; i < correct.size(); ++i) {
            add(correct.substr(0, i) + correct.substr(i + 1),
                PinyinFuzzyFlag::EditMissing);
            if (i + 1 < correct.size() && correct[i] != correct[i + 1]) {
                auto swapped = correct;
                std::swap(swapped[i], swapped[i + 1]);
                add(swapped, PinyinFuzzyFlag::EditSwap);
            }
        }
        for (size_t i = 0; i <= correct.size(); ++i) {
            for (char extra = 'a'; extra <= 'z'; ++extra) {
                const bool repeated = (i && correct[i - 1] == extra) ||
                                      (i < correct.size() && correct[i] == extra);
                add(correct.substr(0, i) + extra + correct.substr(i),
                    repeated ? PinyinFuzzyFlag::EditRepeated
                             : PinyinFuzzyFlag::EditExtra);
            }
        }
    }
}
