// Isolated NineKey confirmation, in raw-key coordinates; no word-specific data.
namespace {
std::string nineKeyCode(std::string_view spelling) {
  constexpr char keys[]="22233344455566677778889999";
  std::string code;
  for(char ch:spelling) {if(ch<'a'||ch>'z')return {};code+=keys[ch-'a'];}
  return code;
}
}
extern "C" FM_API size_t fm_phonetic_options(fm_session* s,char* out,size_t cap){return call(s,[&](auto& x)->size_t{
  if(!x.nineKey)return copy("",out,cap);
  const auto raw=x.context->userInput();size_t begin=x.context->selectedLength();
  while(begin<raw.size()&&(raw[begin]<'2'||raw[begin]>'9'))++begin;
  size_t end=begin;while(end<raw.size()&&raw[end]>='2'&&raw[end]<='9')++end;
  std::vector<std::pair<size_t,std::string>> options;
  for(const auto& item:libime::getPinyinMapV2()){
    if(item.flags()||item.final()==libime::PinyinFinal::Invalid)continue;
    const auto spelling=item.pinyin();const auto code=nineKeyCode(spelling);
    if(!code.empty()&&code.size()<=end-begin&&raw.compare(begin,code.size(),code)==0)
      options.emplace_back(code.size(),spelling);
  }
  std::sort(options.begin(),options.end(),[](const auto&a,const auto&b){return a.first!=b.first?a.first>b.first:a.second<b.second;});
  options.erase(std::unique(options.begin(),options.end()),options.end());
  std::ostringstream result;
  for(const auto& option:options)result<<x.generation<<'\t'<<begin<<'\t'<<begin+option.first<<'\t'<<option.second<<'\n';
  return copy(result.str(),out,cap);
});}
extern "C" FM_API int fm_confirm_phonetic(fm_session* s,size_t begin,size_t end,const char* letters,uint64_t generation){return call(s,[&](auto& x){
  if(!x.nineKey||generation!=x.generation)throw std::invalid_argument("stale phonetic selection");
  const auto raw=x.context->userInput();const std::string spelling=letters?letters:"";
  if(begin<x.context->selectedLength()||begin>=end||end>raw.size()||nineKeyCode(spelling)!=raw.substr(begin,end-begin))
    throw std::invalid_argument("phonetic range mismatch");
  bool valid=false;
  for(const auto& entry:libime::getPinyinMapV2())if(!entry.flags()&&entry.pinyin()==spelling)valid=true;
  if(!valid)throw std::invalid_argument("unknown syllable");
  std::string replacement=spelling;
  if(begin>x.context->selectedLength()&&raw[begin-1]!='\'')replacement="'"+replacement;
  if(end<raw.size()&&raw[end]!='\'')replacement+="'";
  const auto original=raw.substr(begin,end-begin);const auto selected=x.context->selectedLength();
  const auto oldCursor=x.context->cursor();
  x.context->erase(begin,end);x.context->setCursor(begin);x.context->type(std::string_view(replacement));
  x.context->setCursor(std::min(x.context->size(),oldCursor>=end?oldCursor-(end-begin)+replacement.size():oldCursor>=begin?begin+replacement.size():oldCursor));
  x.phoneticUndo.push_back({begin,replacement,original,selected});++x.generation;return 1;
});}
