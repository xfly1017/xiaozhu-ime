#include <libime/core/historybigram.h>
#include <libime/core/userlanguagemodel.h>
#include <libime/pinyin/pinyincontext.h>
#include <libime/pinyin/pinyindictionary.h>
#include <libime/pinyin/pinyinime.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <sstream>

int main(int argc, char** argv) {
  try {
    if (argc < 4) {
      std::cerr << "usage: mature_native_probe dictionary model code...\n";
      return 2;
    }
    libime::PinyinIME ime(std::make_unique<libime::PinyinDictionary>(),
        std::make_unique<libime::UserLanguageModel>(argv[2]));
    ime.dict()->load(libime::PinyinDictionary::SystemDict, argv[1], libime::PinyinDictFormat::Binary);
    ime.setNBest(3);
    ime.setFuzzyFlags({libime::PinyinFuzzyFlag::Inner,
        libime::PinyinFuzzyFlag::CommonTypo, libime::PinyinFuzzyFlag::AdvancedTypo});
    {
      libime::PinyinContext session(&ime);
      session.type(std::string_view("bijiaoqiang"));
      size_t index=session.candidates().size();
      for(size_t j=0;j<session.candidates().size();++j)
        if(session.candidates()[j].toString()=="比较") {index=j;break;}
      if(index==session.candidates().size()) throw std::runtime_error("missing prefix candidate");
      session.select(index);
      if(session.selected() || session.selectedLength()!=6 || session.selectedSentence()!="比较")
        throw std::runtime_error("prefix consumption contract failed");
      session.cancel();
      if(session.selectedLength()!=0 || session.userInput()!="bijiaoqiang")
        throw std::runtime_error("selection rollback contract failed");
      std::cout << "CONTRACT\tprefix-consumption-and-rollback\tPASS\n";
    }
    for (int i=3; i<argc; ++i) {
      libime::PinyinContext session(&ime);
      session.type(std::string_view(argv[i]));
      std::cout << "INPUT\t" << argv[i] << '\n';
      const auto& candidates=session.candidates();
      for (size_t j=0; j<candidates.size() && j<10; ++j)
        std::cout << "CANDIDATE\t" << j << '\t' << candidates[j].toString()
                  << '\t' << candidates[j].score() << '\n';
      if (!candidates.empty()) {
        session.select(0);
        std::cout << "SELECT\t" << session.selectedLength() << '\t'
                  << session.selected() << '\t' << session.selectedSentence() << '\n';
        if(session.selected()) session.learn();
      }
    }
    std::ofstream dictionary("native-user.dict",std::ios::binary);
    ime.dict()->save(libime::PinyinDictionary::UserDict,dictionary,libime::PinyinDictFormat::Binary);
    dictionary.close();
    std::ofstream history("native-user.history",std::ios::binary);
    ime.model()->history().save(history);
    history.close();
    if(!dictionary || !history) throw std::runtime_error("explicit save failed");
    libime::PinyinIME restored(std::make_unique<libime::PinyinDictionary>(),
        std::make_unique<libime::UserLanguageModel>(argv[2]));
    restored.dict()->load(libime::PinyinDictionary::SystemDict,argv[1],libime::PinyinDictFormat::Binary);
    restored.dict()->load(libime::PinyinDictionary::UserDict,"native-user.dict",libime::PinyinDictFormat::Binary);
    std::ifstream saved("native-user.history",std::ios::binary);
    restored.model()->history().load(saved);
    std::ostringstream beforeText,afterText;
    ime.model()->history().dump(beforeText);
    restored.model()->history().dump(afterText);
    if(beforeText.str().empty() || beforeText.str()!=afterText.str())
      throw std::runtime_error("history roundtrip mismatch");
    std::cout << "RESTORE\tloaded-without-error\n";
    std::cout << "CONTRACT\thistory-binary-roundtrip\tPASS\n";
    return 0;
  } catch(const std::exception& e) {
    std::cerr << "ERROR\t" << e.what() << '\n';
    return 1;
  }
}
