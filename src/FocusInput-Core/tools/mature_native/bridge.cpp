#include "bridge.h"
#include "mixed.h"
#include <libime/core/historybigram.h>
#include <libime/core/userlanguagemodel.h>
#include <libime/pinyin/pinyincontext.h>
#include <libime/pinyin/pinyindictionary.h>
#include <libime/pinyin/pinyinime.h>
#include <libime/pinyin/pinyindecoder.h>
#include <fcitx-utils/fs.h>
#include <fcitx-utils/standardpaths.h>
#include <fcitx-utils/utf8.h>
#include <algorithm>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <sstream>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <atomic>
#else
#include <unistd.h>
#endif
#include "learning_store.h"

struct fm_session {
  struct PendingLearning { mature::learning::Key key; mature::learning::Epoch epoch; uint64_t count=0; uint64_t stamp=0; };
  std::string learningDirectory;
  mature::learning::Document appliedLearning;
  // Keyed by word+reading so a repeated commit of the same word before the next
  // save accumulates one counter instead of appending duplicate queue entries.
  std::map<mature::learning::Key,PendingLearning> pendingLearning;
  uint64_t pendingStamp=0;
  std::filesystem::file_time_type wordsStamp{};
  uintmax_t wordsSize=static_cast<uintmax_t>(-1);
  bool compactionExhausted=false;
  bool compactionChecked=false;
  std::string appliedNote;
  std::mutex mutex;
  std::unique_ptr<libime::PinyinIME> engine;
  std::unique_ptr<libime::PinyinContext> context;
  uint64_t generation=1;
  std::unique_ptr<mature::EnglishLexicon> english;
  mature::MixedResult mixed;
  uint64_t mixedGeneration=0;
};
namespace {
thread_local std::string error;
constexpr size_t maxSection=64*1024*1024;
const std::string snapshotMagic="FMLRN001";
void append64(std::string& value,uint64_t number){
  for(unsigned i=0;i<8;++i)value.push_back(static_cast<char>(number>>(i*8)));
}
uint64_t read64(const std::string& value,size_t offset){
  uint64_t number=0;
  for(unsigned i=0;i<8;++i)number|=uint64_t(static_cast<unsigned char>(value.at(offset+i)))<<(i*8);
  return number;
}
uint64_t checksum(const std::string& value){
  uint64_t hash=14695981039346656037ULL;
  for(unsigned char byte:value){hash^=byte;hash*=1099511628211ULL;}
  return hash;
}
void saveAtomic(const std::filesystem::path& target,const std::string& bytes){
#ifdef _WIN32
  static std::atomic<uint64_t> sequence{0};
  auto temporary=target;
  temporary+=L".tmp-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(++sequence);
  HANDLE file=CreateFileW(temporary.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
  if(file==INVALID_HANDLE_VALUE)throw std::runtime_error("snapshot temporary open failed");
  bool closed=false;
  try{
    size_t offset=0;
    while(offset<bytes.size()){
      DWORD written=0;
      if(!WriteFile(file,bytes.data()+offset,static_cast<DWORD>(bytes.size()-offset),&written,nullptr)||!written)
        throw std::runtime_error("snapshot write failed");
      offset+=written;
    }
    if(!FlushFileBuffers(file))throw std::runtime_error("snapshot flush failed");
    const auto closeOk=CloseHandle(file);closed=true;
    if(!closeOk)throw std::runtime_error("snapshot close failed");
    if(!MoveFileExW(temporary.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
      throw std::runtime_error("snapshot replace failed");
  }catch(...){
    if(!closed)CloseHandle(file);
    DeleteFileW(temporary.c_str());
    throw;
  }
#else
  const bool saved=fcitx::StandardPaths::global().safeSave(fcitx::StandardPathsType::Data,target,[&](int fd){
    size_t offset=0;
    while(offset<bytes.size()){
      const auto written=fcitx::fs::safeWrite(fd,bytes.data()+offset,bytes.size()-offset);
      if(written<=0)return false;
      offset+=static_cast<size_t>(written);
    }
    return ::fsync(fd)==0;
  });
  if(!saved)throw std::runtime_error("atomic snapshot save failed");
#endif
}
void loadSnapshot(libime::PinyinIME& engine,const std::filesystem::path& path){
  std::ifstream file(path,std::ios::binary|std::ios::ate);
  if(!file)throw std::runtime_error("snapshot open failed");
  const auto length=file.tellg();
  if(length<32 || length>static_cast<std::streamoff>(2*maxSection+32))
    throw std::runtime_error("invalid snapshot size");
  std::string bytes(static_cast<size_t>(length),'\0');file.seekg(0);
  if(!file.read(bytes.data(),bytes.size()))throw std::runtime_error("snapshot read failed");
  if(bytes.compare(0,8,snapshotMagic)!=0)throw std::runtime_error("unsupported snapshot version");
  const auto dictSize=read64(bytes,8),historySize=read64(bytes,16);
  if(dictSize>maxSection || historySize>maxSection || dictSize+historySize!=bytes.size()-32)
    throw std::runtime_error("invalid snapshot sections");
  if(checksum(bytes.substr(0,bytes.size()-8))!=read64(bytes,bytes.size()-8))
    throw std::runtime_error("snapshot checksum mismatch");
  std::istringstream dict(bytes.substr(24,dictSize),std::ios::binary);
  std::istringstream history(bytes.substr(24+dictSize,historySize),std::ios::binary);
  engine.dict()->load(libime::PinyinDictionary::UserDict,dict,libime::PinyinDictFormat::Binary);
  engine.model()->history().load(history);
}
bool validLearnedWord(const mature::learning::Key& key) {
  if(!fcitx::utf8::validate(key.first))return false;
  auto encoded=libime::PinyinEncoder::encodeFullPinyin(key.second);
  return !encoded.empty() && encoded.size()/2==fcitx::utf8::length(key.first) && encoded.size()<=64;
}
// A key is shared across devices only when libime would register it as a new
// user word. The base dictionary already carries those words on every device,
// and a whole composed sentence is not a word, so neither belongs in the shared
// list. Existing shared keys are always allowed to keep their counter.
bool baseWord(fm_session& s,const mature::learning::Key& key) {
  return s.engine->dict()->lookupWord(libime::PinyinDictionary::SystemDict,key.second,key.first).has_value();
}
bool sharedWord(const fm_session& s,const mature::learning::Key& key) {
  auto i=s.appliedLearning.entries.find(key);
  return i!=s.appliedLearning.entries.end() && s.appliedLearning.total(i->second)>0;
}
bool shareable(fm_session& s,const mature::learning::Key& key) {
  if(sharedWord(s,key))return true;
  if(mature::learning::syllables(key.second)>mature::learning::MaxSharedSyllables)return false;
  return !baseWord(s,key);
}
constexpr size_t maxPendingLearning=128;
void queueLearning(fm_session& s,const mature::learning::Key& key) {
  if(!shareable(s,key))return;
  auto& pending=s.pendingLearning[key];
  pending.key=key;
  auto i=s.appliedLearning.entries.find(key);
  pending.epoch=i==s.appliedLearning.entries.end()?mature::learning::Epoch{}:i->second.deleted;
  pending.count=std::min<uint64_t>(1000000,pending.count+1);
  pending.stamp=++s.pendingStamp;
  // Bounded retry: capacity-refused keys stay pending, but the queue can never
  // grow without limit or turn into an unbounded replay log.
  while(s.pendingLearning.size()>maxPendingLearning) {
    auto oldest=s.pendingLearning.begin();
    for(auto i=s.pendingLearning.begin();i!=s.pendingLearning.end();++i)
      if(i->second.stamp<oldest->second.stamp)oldest=i;
    s.pendingLearning.erase(oldest);
  }
}
bool appendQuarantine(const std::filesystem::path& dir,const std::string& rows) {
  if(rows.empty())return true;
  std::error_code error;
  auto path=dir/"words.quarantine-v1";
  if(std::filesystem::exists(path,error) && std::filesystem::file_size(path,error)>4*1024*1024)
    std::filesystem::rename(path,dir/"words.quarantine-v1.1",error);
  // A merge can hand the same row back on a later session, so the archive is
  // keyed by word and reading: it stays a distinct-row copy instead of an
  // append log that grows every launch.
  std::set<std::string> seen;
  {
    std::ifstream existing(path,std::ios::binary);
    std::string line;
    while(std::getline(existing,line)) {
      std::vector<std::string> field;std::istringstream row(line);std::string part;
      while(std::getline(row,part,'\t'))field.push_back(part);
      if(field.size()>=3 && field[0]=="W") seen.insert(field[1]+'\t'+field[2]);
    }
  }
  std::string fresh;
  std::istringstream input(rows);std::string line;
  while(std::getline(input,line)) {
    std::vector<std::string> field;std::istringstream row(line);std::string part;
    while(std::getline(row,part,'\t'))field.push_back(part);
    if(field.size()<3 || field[0]!="W")continue;
    if(seen.insert(field[1]+'\t'+field[2]).second) fresh+=line+'\n';
  }
  if(fresh.empty())return true;
  std::ofstream out(path,std::ios::binary|std::ios::app);
  if(!out)return false;
  out<<fresh;out.flush();
  return static_cast<bool>(out);
}
// Rows this device already compacted away: a one-off sentence, or a word the
// system dictionary ships. Merge skips them when an older client, or an older
// cloud snapshot, offers them again - without that the union merge would hand
// them back on every sync and the document would never settle. Only word keys are
// stored, never counters, and a key is only added after the deterministic rule
// fired for it.
constexpr uintmax_t maxRedundantBytes=1024*1024;
std::set<std::string> redundantKeys(const std::filesystem::path& dir) {
  std::set<std::string> keys;
  std::ifstream in(dir/"learning-redundant-v1.tsv",std::ios::binary);
  std::string line;
  while(std::getline(in,line)) if(!line.empty()) keys.insert(line);
  return keys;
}
void rememberRedundant(const std::filesystem::path& dir,const std::set<std::string>& keys) {
  if(keys.empty())return;
  std::error_code error;
  auto path=dir/"learning-redundant-v1.tsv";
  if(std::filesystem::exists(path,error) && std::filesystem::file_size(path,error)>maxRedundantBytes)return;
  std::ofstream out(path,std::ios::binary|std::ios::app);
  if(!out)return;
  for(const auto& key:keys) out<<key<<'\n';
}
// Reclaims rows that carry no cross-device value. The candidate document is only
// adopted after the quarantine copy is on disk, so a read-only or full volume
// keeps the previous state instead of losing the user's rows. Entries with a
// tombstone or a count above one are never touched. Two rules, both read off the
// document (plus the base dictionary when a session is available):
//   * a one-off selection longer than four syllables is a sentence, not a word;
//   * a one-off word the system dictionary already ships is on every device.
// The merge path has no session, so it applies the first rule only; the next
// save on that device finishes the job.
size_t compactLearning(const std::filesystem::path& dir,mature::learning::Document& document,
    fm_session* session,const std::vector<mature::learning::Key>& protect={}) {
  std::string quarantine;size_t sentenceRows=0,baseRows=0;
  std::set<std::string> redundant;
  auto candidate=document;
  const auto changed=candidate.compact([&](const mature::learning::Key& key,uint64_t){
    if(std::find(protect.begin(),protect.end(),key)!=protect.end())return false;
    if(mature::learning::syllables(key.second)>mature::learning::MaxSharedSyllables){
      ++sentenceRows;redundant.insert(mature::learning::hex(key.first)+'\t'+key.second);return true;
    }
    if(session && baseWord(*session,key)){
      ++baseRows;redundant.insert(mature::learning::hex(key.first)+'\t'+key.second);return true;
    }
    return false;
  },quarantine);
  if(!changed)return 0;
  if(!appendQuarantine(dir,quarantine))return 0;
  document=std::move(candidate);
  rememberRedundant(dir,redundant);
  std::ofstream log(dir/"learning-compaction.tsv",std::ios::binary|std::ios::app);
  if(log)log<<std::time(nullptr)<<'\t'<<changed<<'\t'<<sentenceRows<<'\t'<<baseRows<<'\n';
  return changed;
}
void cacheWordsState(fm_session& s,const std::filesystem::path& dir) {
  std::error_code error;
  const auto target=dir/"words.sync";
  const auto size=std::filesystem::file_size(target,error);
  s.wordsSize=error?static_cast<uintmax_t>(-1):static_cast<uintmax_t>(size);
  const auto stamp=std::filesystem::last_write_time(target,error);
  s.wordsStamp=error?std::filesystem::file_time_type{}:stamp;
}
void applyWords(fm_session& s,const mature::learning::Document& document) {
  for(const auto& [key,e]:document.entries) {
    auto encoded=libime::PinyinEncoder::encodeFullPinyin(key.second);
    if(!validLearnedWord(key))throw std::invalid_argument("invalid learned reading");
    if(document.total(e)) s.engine->dict()->addWord(libime::PinyinDictionary::UserDict,key.second,key.first);
    else {
      s.engine->dict()->removeWord(libime::PinyinDictionary::UserDict,key.second,key.first);
      s.engine->model()->history().forget(key.first);
    }
  }
  s.appliedLearning=document;
}
// Called from the typing path, so it never throws and never re-reads an
// unchanged document: a corrupt or locked store degrades learning, not input.
void refreshWords(fm_session& s) {
  if(s.learningDirectory.empty() || s.context->size())return;
  const auto dir=std::filesystem::u8path(s.learningDirectory);
  std::error_code error;
  const auto target=dir/"words.sync";
  const auto size=std::filesystem::file_size(target,error);
  if(error)return;
  const auto stamp=std::filesystem::last_write_time(target,error);
  if(!error && static_cast<uintmax_t>(size)==s.wordsSize && stamp==s.wordsStamp)return;
  try {
    const auto text=mature::learning::read(target);
    if(text.empty()||text==s.appliedLearning.serialize(false)) {cacheWordsState(s,dir);return;}
    applyWords(s,mature::learning::Document::parse(text));
    cacheWordsState(s,dir);
    s.appliedNote.clear();
  }catch(const std::exception& e) {
    s.appliedNote=e.what();
  }
}
size_t copy(const std::string& text,char* out,size_t cap) {
  if(out && cap){const auto n=std::min(text.size(),cap-1);std::memcpy(out,text.data(),n);out[n]=0;}
  return text.size()+1;
}
template<class F> auto call(fm_session* s,F function)->decltype(function(*s)) {
  using R=decltype(function(*s));
  try {
    error.clear();
    if(!s)throw std::invalid_argument("null session");
    std::lock_guard<std::mutex> lock(s->mutex);
    return function(*s);
  } catch(const std::exception& e){error=e.what();return R{};}
    catch(...){error="unknown native exception";return R{};}
}
const libime::SentenceResult& candidate(fm_session& s,size_t index) {
  const auto& all=s.context->candidates();
  if(index>=all.size())throw std::out_of_range("candidate index");
  return all[index];
}
const mature::MixedResult& mixed(fm_session& s){
  if(s.mixedGeneration!=s.generation){
    s.mixed=s.english?s.english->query(*s.context):mature::MixedResult{};
    s.mixedGeneration=s.generation;
  }
  return s.mixed;
}
const mature::MixedCandidate& mixedCandidate(fm_session& s,size_t index,uint64_t generation){
  if(generation!=s.generation)throw std::invalid_argument("stale mixed candidate generation");
  const auto& all=mixed(s).candidates;
  if(index>=all.size())throw std::out_of_range("mixed candidate index");
  return all[index];
}
}
extern "C" FM_API uint32_t fm_abi_version(void){return 1;}
extern "C" FM_API fm_session* fm_create(const char* dict,const char* model,const char* user) {
  try {
    error.clear();
    if(!dict||!model)throw std::invalid_argument("dictionary/model required");
    auto s=std::make_unique<fm_session>();
    s->engine=std::make_unique<libime::PinyinIME>(std::make_unique<libime::PinyinDictionary>(),
        std::make_unique<libime::UserLanguageModel>(model));
    s->engine->dict()->load(libime::PinyinDictionary::SystemDict,dict,libime::PinyinDictFormat::Binary);
    s->engine->setNBest(3);
    s->engine->setFuzzyFlags({libime::PinyinFuzzyFlag::VE_UE,libime::PinyinFuzzyFlag::Inner,
        libime::PinyinFuzzyFlag::CommonTypo,libime::PinyinFuzzyFlag::AdvancedTypo});
    if(user&&*user){
      s->learningDirectory=user;
      const auto dir=std::filesystem::u8path(user);
      bool restored=false;
      if(std::filesystem::exists(dir/"learning.snapshot")) {
        try { loadSnapshot(*s->engine,dir/"learning.snapshot"); restored=true; }
        catch(const std::exception& e) {
          // The mergeable word state is authoritative, so a truncated or foreign
          // snapshot must never stop the keyboard from starting: keep the file
          // for diagnosis and rebuild the local model from words.sync.
          s->appliedNote=e.what();
          std::error_code error;
          std::filesystem::rename(dir/"learning.snapshot",dir/"learning.snapshot.bad",error);
        }
      }
      if(!restored) {
        if(std::filesystem::exists(dir/"user.dict")) {
          std::ifstream in(dir/"user.dict",std::ios::binary);
          if(!in)throw std::runtime_error("dictionary open failed");
          s->engine->dict()->load(libime::PinyinDictionary::UserDict,in,libime::PinyinDictFormat::Binary);
        }
        if(std::filesystem::exists(dir/"user.history")){
          std::ifstream in(dir/"user.history",std::ios::binary);
          if(!in)throw std::runtime_error("history open failed");
          s->engine->model()->history().load(in);
        }
      }
    }
    s->context=std::make_unique<libime::PinyinContext>(s->engine.get());
    refreshWords(*s);
    return s.release();
  }catch(const std::exception& e){error=e.what();return nullptr;}
   catch(...){error="unknown native exception";return nullptr;}
}
extern "C" FM_API void fm_destroy(fm_session* s){delete s;}
extern "C" FM_API size_t fm_error(char* out,size_t cap){return copy(error,out,cap);}
extern "C" FM_API int fm_type(fm_session* s,const char* text){return call(s,[&](auto& x){
  refreshWords(x);
  if(!text)throw std::invalid_argument("input required");
  const std::string raw(text);
  const auto alphabet=x.english?"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ'":"abcdefghijklmnopqrstuvwxyz'";
  if(raw.find_first_not_of(alphabet)!=std::string::npos || x.context->size()+raw.size()>64)
    throw std::invalid_argument("full pinyin input must be ASCII and at most 64 bytes");
  if(!raw.empty()){
    if(!x.context->type(std::string_view(raw)))throw std::runtime_error("input rejected");
    ++x.generation;
  }
  return 1;
});}
extern "C" FM_API int fm_load_english(fm_session* s,const char* path){return call(s,[&](auto& x){
  if(!path||!*path)throw std::invalid_argument("English dictionary required");
  if(x.context->size())throw std::logic_error("English dictionary requires empty composition");
  auto dictionary=std::make_unique<mature::EnglishLexicon>(std::filesystem::u8path(path));
  x.english=std::move(dictionary);++x.generation;return 1;
});}
extern "C" FM_API size_t fm_mixed_count(fm_session* s){return call(s,[](auto& x){return mixed(x).candidates.size();});}
extern "C" FM_API int fm_mixed_truncated(fm_session* s){return call(s,[](auto& x){return int(mixed(x).budgetExhausted);});}
extern "C" FM_API size_t fm_mixed_read(fm_session* s,size_t index,uint64_t generation,size_t* end,char* out,size_t cap){return call(s,[&](auto& x)->size_t{
  if(!end)throw std::invalid_argument("mixed end output required");
  const auto& value=mixedCandidate(x,index,generation);
  *end=value.spans.back().end;return copy(value.text,out,cap);
});}
extern "C" FM_API size_t fm_mixed_span_count(fm_session* s,size_t index,uint64_t generation){return call(s,[&](auto& x){
  return mixedCandidate(x,index,generation).spans.size();
});}
extern "C" FM_API size_t fm_mixed_span(fm_session* s,size_t index,size_t span,uint64_t generation,size_t* begin,size_t* end,int* english,char* out,size_t cap){return call(s,[&](auto& x)->size_t{
  if(!begin||!end||!english)throw std::invalid_argument("mixed span outputs required");
  const auto& candidate=mixedCandidate(x,index,generation);
  if(span>=candidate.spans.size())throw std::out_of_range("mixed span index");
  const auto& value=candidate.spans[span];
  *begin=value.begin;*end=value.end;*english=value.english;return copy(value.text,out,cap);
});}
extern "C" FM_API int fm_mixed_select(fm_session* s,size_t index,uint64_t generation){return call(s,[&](auto& x){
  const auto& value=mixedCandidate(x,index,generation);
  const auto length=value.spans.back().end-x.context->selectedLength();
  x.context->selectCustom(length,value.text);++x.generation;return 1;
});}
extern "C" FM_API int fm_mixed_select_prefix(fm_session* s,size_t index,size_t count,uint64_t generation){return call(s,[&](auto& x){
  const auto& value=mixedCandidate(x,index,generation);
  if(!count || count>value.spans.size())throw std::out_of_range("mixed prefix span count");
  std::string text;
  for(size_t i=0;i<count;++i)text+=value.spans[i].text;
  const auto length=value.spans[count-1].end-x.context->selectedLength();
  x.context->selectCustom(length,text);++x.generation;return 1;
});}
extern "C" FM_API int fm_clear(fm_session* s){return call(s,[](auto& x){x.context->clear();++x.generation;return 1;});}
extern "C" FM_API int fm_set_correction(fm_session* s,int profile){return call(s,[&](auto& x){
  const int maximumProfile=
#ifdef FM_EXPERIMENTAL_EDIT_GRAPH
      2;
#else
      1;
#endif
  if(profile<0 || profile>maximumProfile)throw std::invalid_argument("unknown correction profile");
  if(x.context->size())throw std::logic_error("correction configuration requires empty composition");
  const auto flags=libime::PinyinFuzzyFlags{libime::PinyinFuzzyFlag::VE_UE,libime::PinyinFuzzyFlag::Inner,
      libime::PinyinFuzzyFlag::CommonTypo,libime::PinyinFuzzyFlag::AdvancedTypo};
  if(profile){
    auto builtin=libime::BuiltinPinyinCorrectionProfile::Qwerty;
#ifdef FM_EXPERIMENTAL_EDIT_GRAPH
    if(profile==2)builtin=libime::BuiltinPinyinCorrectionProfile::GeneralEdits;
#endif
    auto correction=std::make_shared<libime::PinyinCorrectionProfile>(builtin);
    x.engine->setCorrectionProfile(std::move(correction));
    auto enabled=flags|libime::PinyinFuzzyFlag::Correction;
#ifdef FM_EXPERIMENTAL_EDIT_GRAPH
    if(profile==2)enabled|=libime::PinyinFuzzyFlags{libime::PinyinFuzzyFlag::EditSwap,libime::PinyinFuzzyFlag::EditMissing,
        libime::PinyinFuzzyFlag::EditExtra,libime::PinyinFuzzyFlag::EditRepeated};
#endif
    x.engine->setFuzzyFlags(enabled);
  }else{
    x.engine->setFuzzyFlags(flags);
    x.engine->setCorrectionProfile(nullptr);
  }
  ++x.generation;return 1;
});}
extern "C" FM_API int fm_cursor(fm_session* s,size_t pos){return call(s,[&](auto& x){
  if(pos>x.context->size())throw std::out_of_range("cursor position");
  x.context->setCursor(pos);++x.generation;return 1;
});}
extern "C" FM_API int fm_backspace(fm_session* s){return call(s,[](auto& x){
  if(x.context->selectedLength())x.context->cancel();
  else if(x.context->cursor())x.context->erase(x.context->cursor()-1,x.context->cursor());
  ++x.generation;return 1;
});}
extern "C" FM_API uint64_t fm_generation(fm_session* s){return call(s,[](auto& x){return x.generation;});}
extern "C" FM_API size_t fm_count(fm_session* s){return call(s,[](auto& x){return x.context->candidates().size();});}
extern "C" FM_API size_t fm_text(fm_session* s,int field,size_t index,char* out,size_t cap){return call(s,[&](auto& x)->size_t{
  std::string value;
  switch(field){
    case 0:value=x.context->userInput();break;
    case 1:value=x.context->preedit();break;
    case 2:value=x.context->selectedSentence();break;
    case 3:value=candidate(x,index).toString();break;
    default:throw std::invalid_argument("unknown text field");
  }
  return copy(value,out,cap);
});}
extern "C" FM_API size_t fm_candidate_end(fm_session* s,size_t index){return call(s,[&](auto& x)->size_t{
  const auto& result=candidate(x,index);
  return result.sentence().empty()?x.context->selectedLength():
      x.context->selectedLength()+result.sentence().back()->to()->index();
});}
extern "C" FM_API size_t fm_selected_length(fm_session* s){return call(s,[](auto& x){return x.context->selectedLength();});}
extern "C" FM_API size_t fm_raw_cursor(fm_session* s){return call(s,[](auto& x){return x.context->cursor();});}
extern "C" FM_API size_t fm_preedit_cursor(fm_session* s){return call(s,[](auto& x){return x.context->preeditWithCursor().second;});}
extern "C" FM_API size_t fm_candidate_read(fm_session* s,size_t index,uint64_t generation,
                                           size_t* end,char* out,size_t cap){return call(s,[&](auto& x)->size_t{
  if(generation!=x.generation)throw std::invalid_argument("stale candidate generation");
  if(!end)throw std::invalid_argument("candidate end output required");
  const auto& result=candidate(x,index);
  const auto value=result.toString();
  *end=result.sentence().empty()?x.context->selectedLength():
      x.context->selectedLength()+result.sentence().back()->to()->index();
  return copy(value,out,cap);
});}
extern "C" FM_API int fm_select(fm_session* s,size_t index,uint64_t generation){return call(s,[&](auto& x){
  if(generation!=x.generation)throw std::invalid_argument("stale candidate generation");
  candidate(x,index);x.context->select(index);++x.generation;return 1;
});}
extern "C" FM_API int fm_complete(fm_session* s){return call(s,[](auto& x){return int(x.context->selected());});}
extern "C" FM_API int fm_debug_search(fm_session* s,size_t nbest,size_t beam,size_t frame){return call(s,[&](auto& x){
  if(x.context->size())throw std::logic_error("search configuration requires empty composition");
  if(!nbest || nbest>64 || beam>1024 || frame>1024)throw std::invalid_argument("debug search bounds");
  x.engine->setNBest(nbest);x.engine->setBeamSize(beam);x.engine->setFrameSize(frame);
  ++x.generation;return 1;
});}
extern "C" FM_API size_t fm_debug_candidate(fm_session* s,size_t index,uint64_t generation,char* out,size_t cap){return call(s,[&](auto& x)->size_t{
  if(generation!=x.generation)throw std::invalid_argument("stale candidate generation");
  const auto& value=candidate(x,index);std::ostringstream trace;
  trace<<"SCORE\t"<<value.score()<<'\n';
  for(const auto* node:value.sentence()){
    const auto& pinyin=node->template as<libime::PinyinLatticeNode>();
    trace<<"NODE\t"<<node->word()<<'\t'<<node->from()->index()+x.context->selectedLength()
         <<'\t'<<node->to()->index()+x.context->selectedLength()<<'\t'<<node->cost()
         <<'\t'<<node->score()<<'\t'<<pinyin.isCorrection()<<'\t'
         <<libime::PinyinEncoder::decodeFullPinyin(pinyin.encodedPinyin())<<'\n';
  }
  return copy(trace.str(),out,cap);
});}
extern "C" FM_API int fm_ack_commit(fm_session* s,int learn){return call(s,[&](auto& x){
  if(!x.learningDirectory.empty() && std::filesystem::exists(std::filesystem::u8path(x.learningDirectory)/"learning-disabled"))learn=0;
  if(!x.context->selected())throw std::logic_error("composition is not fully selected");
  if(learn){
    auto word=x.context->selectedSentence();auto reading=x.context->selectedFullPinyin();
    if(validLearnedWord({word,reading}) && word.find_first_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ")==std::string::npos)
      queueLearning(x,mature::learning::Key{word,reading});
    x.context->learn();
  }
  x.context->clear();++x.generation;return 1;
});}
extern "C" FM_API int fm_save(fm_session* s,const char* user){return call(s,[&](auto& x){
  if(!user||!*user)throw std::invalid_argument("user directory required");
  const auto dir=std::filesystem::u8path(user);
  std::filesystem::create_directories(dir);
  mature::learning::FileLock fileLock(dir/"learning.lock");
  auto document=mature::learning::load(dir);
  const auto device=mature::learning::device(dir,saveAtomic);
  std::vector<mature::learning::Key> committed;
  std::vector<mature::learning::Key> dropped;
  // Reclaim before admission so a full document can still take a new word. The
  // first save of a session always runs the full rule once: a sync may have
  // merged an older device's rows back in, and only this side has the base
  // dictionary that proves those words are redundant. Once nothing is left to
  // reclaim, the scan is skipped until pressure returns.
  const bool pressure=document.entries.size()>=mature::learning::MaxRows;
  if(!x.compactionChecked || (pressure && !x.compactionExhausted)) {
    const auto removed=compactLearning(dir,document,&x);
    x.compactionChecked=true;
    if(pressure)x.compactionExhausted=removed==0;
  }
  for(auto& [key,pending]:x.pendingLearning) {
    auto found=document.entries.find(key);
    const auto epoch=found==document.entries.end()?mature::learning::Epoch{}:found->second.deleted;
    // An epoch change means the word was forgotten after it was queued; a stale
    // selection must never undo that deletion.
    if(epoch!=pending.epoch) {dropped.push_back(key);continue;}
    // Capacity is per entry: a refused new word stays queued and the counters of
    // every other word still reach the disk in this same save.
    if(document.learn(key,device,pending.count,true)==mature::learning::Learn::Deferred) continue;
    committed.push_back(key);
  }
  std::string state;
  try {state=document.serialize();}
  catch(const std::runtime_error&) {
    // The byte budget is the second capacity limit; reclaim and retry once, but
    // never evict a word that is being committed by this very save.
    if(!compactLearning(dir,document,&x,committed))throw;
    state=document.serialize();
  }
  // The mergeable word state is authoritative. A later history save failure
  // must not replay these committed word counters on the next save attempt.
  saveAtomic(dir/"words.sync",state);
  cacheWordsState(x,dir);
  for(const auto& key:committed)x.pendingLearning.erase(key);
  for(const auto& key:dropped)x.pendingLearning.erase(key);
  const bool reload=std::filesystem::exists(dir/"learning.snapshot");
  if(reload) loadSnapshot(*x.engine,dir/"learning.snapshot");
  applyWords(x,document);
  if(reload)for(const auto& key:committed)x.engine->model()->history().add(std::vector<std::string>{key.first});
  std::ostringstream dict(std::ios::binary),history(std::ios::binary);
  x.engine->dict()->save(libime::PinyinDictionary::UserDict,dict,libime::PinyinDictFormat::Binary);
  x.engine->model()->history().save(history);
  if(!dict||!history)throw std::runtime_error("save write failed");
  const auto dictionary=dict.str(),hist=history.str();
  if(dictionary.size()>maxSection || hist.size()>maxSection)throw std::runtime_error("snapshot section too large");
  auto bytes=snapshotMagic;append64(bytes,dictionary.size());append64(bytes,hist.size());
  bytes+=dictionary;bytes+=hist;append64(bytes,checksum(bytes));
  const auto target=std::filesystem::absolute(dir/"learning.snapshot");
  saveAtomic(target,bytes);
  return 1;
});}

extern "C" FM_API size_t fm_learning_export(const char* user,char* out,size_t cap){
  try {error.clear();if(!user||!*user)throw std::invalid_argument("user required");const auto dir=std::filesystem::u8path(user);std::filesystem::create_directories(dir);mature::learning::FileLock lock(dir/"learning.lock");return copy(mature::learning::load(dir).serialize(),out,cap);}catch(const std::exception& e){error=e.what();return 0;}
}
extern "C" FM_API int fm_learning_merge(const char* user,const char* incoming){
  try {error.clear();if(!user||!*user||!incoming)throw std::invalid_argument("learning merge arguments");auto remote=mature::learning::Document::parse(incoming);for(const auto& [key,e]:remote.entries)if(!validLearnedWord(key))throw std::invalid_argument("invalid learned reading");const auto dir=std::filesystem::u8path(user);std::filesystem::create_directories(dir);mature::learning::FileLock lock(dir/"learning.lock");
    // Rows this device already proved redundant stay out, so an older client or an
    // older cloud snapshot cannot hand them back on every sync. Deletions are
    // never filtered, only single-use rows of words the base dictionary carries.
    const auto redundant=redundantKeys(dir);
    if(!redundant.empty())for(auto i=remote.entries.begin();i!=remote.entries.end();) {
      const auto& e=i->second;
      if(e.deleted.first==0 && remote.total(e)<=1 &&
         redundant.count(mature::learning::hex(i->first.first)+'\t'+i->first.second)) i=remote.entries.erase(i);
      else ++i;
    }
    auto document=mature::learning::load(dir);document.merge(remote);
    // Capacity is normalized here as well: reclaim the same deterministic rows a
    // save would, and only reject when nothing is left to reclaim. A rejected
    // merge leaves the stored document untouched.
    if(document.overCapacity())compactLearning(dir,document,nullptr);
    if(document.overCapacity())throw std::runtime_error("learning capacity reached");
    saveAtomic(dir/"words.sync",document.serialize());return 1;}catch(const std::exception& e){error=e.what();return 0;}
}
extern "C" FM_API int fm_learning_forget(const char* user,const char* word,const char* reading){
  try {error.clear();if(!user||!*user||!word||!reading||!validLearnedWord({word,reading}))throw std::invalid_argument("learning delete arguments");const auto dir=std::filesystem::u8path(user);std::filesystem::create_directories(dir);mature::learning::FileLock lock(dir/"learning.lock");auto document=mature::learning::load(dir);document.forget({word,reading},mature::learning::device(dir,saveAtomic));saveAtomic(dir/"words.sync",document.serialize());return 1;}catch(const std::exception& e){error=e.what();return 0;}
}
