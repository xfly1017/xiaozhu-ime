#include "mixed.h"
#include <libime/pinyin/pinyincontext.h>
#include <libime/pinyin/pinyindata.h>
#include <libime/pinyin/pinyindecoder.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace mature {
namespace {
bool lowerAscii(const std::string& word){
  return !word.empty() && word.find_first_not_of("abcdefghijklmnopqrstuvwxyz")==std::string::npos;
}
struct ChineseOption {std::string text;float score;};
struct EnglishMatch {size_t begin,end;unsigned frequency;};
}
EnglishLexicon::EnglishLexicon(const std::filesystem::path& path){
  if(std::filesystem::file_size(path)>16*1024*1024)throw std::runtime_error("English lexicon too large");
  std::ifstream input(path);
  if(!input)throw std::runtime_error("English lexicon open failed");
  std::string line;
  while(std::getline(input,line)){
    std::istringstream row(line);unsigned frequency;std::string word;
    if(row>>frequency>>word && lowerAscii(word) && word.size()>=2 && word.size()<=32)
      words_[word]=frequency;
  }
  if(input.bad() || words_.empty())throw std::runtime_error("invalid English lexicon");
  for(const auto& entry:libime::getPinyinMapV2())
    if(!entry.flags() && entry.final()!=libime::PinyinFinal::Zero)syllables_.insert(entry.pinyin());
}
bool EnglishLexicon::fullPinyin(const std::string& word) const {
  std::vector<bool> reachable(word.size()+1);reachable[0]=true;
  for(size_t i=0;i<word.size();++i){
    if(!reachable[i])continue;
    if(word[i]=='\'' && i>0 && i+1<word.size()){
      reachable[i+1]=true;
    }else{
      for(size_t length=1;length<=6 && i+length<=word.size();++length){
        if(syllables_.contains(word.substr(i,length)))reachable[i+length]=true;
      }
    }
  }
  return reachable.back();
}
MixedResult EnglishLexicon::query(libime::PinyinContext& context) const {
  MixedResult result;
  const auto offset=context.selectedLength();
  const std::string raw=context.userInput().substr(offset);
  if(raw.empty() || raw.size()>64)return result;
  // Prefer an intact pinyin interpretation over speculative lowercase English splits.
  if(raw.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")==std::string::npos && fullPinyin(raw))return result;
  std::vector<EnglishMatch> matches;
  for(size_t begin=0;begin<raw.size();++begin){
    for(size_t length=2;length<=32 && begin+length<=raw.size();++length){
      auto word=raw.substr(begin,length);bool explicitCase=false;
      for(char& c:word)if(c>='A' && c<='Z'){c+=('a'-'A');explicitCase=true;}
      if(!lowerAscii(word))continue;
      const auto found=words_.find(word);
      if(found==words_.end() || (!explicitCase && (length<3 || fullPinyin(word))))continue;
      matches.push_back({begin,begin+length,found->second});
    }
  }
  std::sort(matches.begin(),matches.end(),[](const auto& a,const auto& b){
    if(a.begin!=b.begin)return a.begin<b.begin;
    if(a.end!=b.end)return a.end>b.end;
    return a.frequency>b.frequency;
  });
  if(matches.empty())return result;
  std::map<std::pair<size_t,size_t>,std::vector<ChineseOption>> cache;
  size_t decodes=0,visits=0;
  const auto initialWords=context.selectedWords();
  auto chinese=[&](size_t begin,size_t end)->const std::vector<ChineseOption>&{
    const auto key=std::make_pair(begin,end);
    if(const auto old=cache.find(key);old!=cache.end())return old->second;
    auto& options=cache[key];
    if(++decodes>128){result.budgetExhausted=true;return options;}
    const auto code=raw.substr(begin,end-begin);
    if(code.empty() || code.find_first_not_of("abcdefghijklmnopqrstuvwxyz'")!=std::string::npos || !fullPinyin(code))return options;
    libime::PinyinContext part(context.ime());part.setContextWords(initialWords);
    part.type(std::string_view(code));
    for(const auto& candidate:part.candidates()){
      if(candidate.sentence().empty() || candidate.sentence().back()->to()->index()!=code.size())continue;
      bool valid=true;
      for(const auto* node:candidate.sentence())
        if(!node->word().empty() && node->as<libime::PinyinLatticeNode>().encodedPinyin().empty())valid=false;
      const auto text=candidate.toString();
      if(!valid || text.empty() || text.find_first_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos)continue;
      options.push_back({text,candidate.score()});
      if(options.size()==3)break;
    }
    return options;
  };
  auto append=[&](MixedCandidate path,size_t begin,size_t end,bool english,const std::string& text){
    path.text+=text;path.spans.push_back({offset+begin,offset+end,english,text});return path;
  };
  std::function<void(size_t,MixedCandidate,bool)> walk;
  walk=[&](size_t cursor,MixedCandidate path,bool hasChinese){
    if(++visits>512){result.budgetExhausted=true;return;}
    if(cursor==raw.size()){
      if(hasChinese && !path.spans.empty())result.candidates.push_back(std::move(path));
      return;
    }
    if(!path.spans.empty())for(const auto& option:chinese(cursor,raw.size())){
      auto whole=append(path,cursor,raw.size(),false,option.text);
      whole.chineseScore+=option.score;result.candidates.push_back(std::move(whole));
    }
    for(const auto& match:matches){
      if(match.begin<cursor || (!path.spans.empty() && match.begin==cursor))continue;
      auto addEnglish=[&](MixedCandidate prefix,bool chineseSeen){
        auto next=append(std::move(prefix),match.begin,match.end,true,raw.substr(match.begin,match.end-match.begin));
        next.englishWeight+=std::log1p(match.frequency);
        walk(match.end,std::move(next),chineseSeen);
      };
      if(match.begin==cursor)addEnglish(path,hasChinese);
      else for(const auto& option:chinese(cursor,match.begin)){
        auto prefix=append(path,cursor,match.begin,false,option.text);
        prefix.chineseScore+=option.score;addEnglish(std::move(prefix),true);
      }
      if(result.budgetExhausted)return;
    }
  };
  walk(0,{},false);
  // Diagnostic ordering only. No calibrated Chinese/English joint model exists yet.
  std::stable_sort(result.candidates.begin(),result.candidates.end(),[](const auto& a,const auto& b){
    if(a.spans.size()!=b.spans.size())return a.spans.size()<b.spans.size();
    if(a.chineseScore!=b.chineseScore)return a.chineseScore>b.chineseScore;
    return a.englishWeight>b.englishWeight;
  });
  std::unordered_set<std::string> seen;
  std::erase_if(result.candidates,[&](const auto& candidate){return !seen.insert(candidate.text).second;});
  return result;
}
}
