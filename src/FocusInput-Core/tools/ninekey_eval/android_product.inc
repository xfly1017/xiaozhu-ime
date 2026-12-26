extern "C" FM_API int fm_android_context(fm_session*s,const char*prefix){return call(s,[&](auto&x){
 x.context->setContextWords(prefix&&*prefix?std::vector<std::string>{prefix}:std::vector<std::string>{});return 1;
});}
extern "C" FM_API int fm_android_learn(fm_session*s,const char*word,const char*reading,const char*user){
 int result=call(s,[&](auto&x){
  if(!word||!*word||!reading||!*reading)throw std::invalid_argument("learning path required");
  auto encoded=libime::PinyinEncoder::encodeFullPinyin(reading);
  if(encoded.empty())throw std::invalid_argument("invalid learning reading");
  if(!validLearnedWord({word,reading}))return 1;
  mature::learning::Key key{word,reading};
  // The whole composed sentence is submitted here as one Custom selection, which
  // libime exempts from its four-syllable rule. Keep both stores out of that
  // growth path: the shared list would gain one permanent row per commit, and the
  // local user dictionary a word no decoder would have registered. The text the
  // user typed is not affected.
  if(!sharedWord(x,key) && mature::learning::syllables(reading)>mature::learning::MaxSharedSyllables)return 1;
  // Register the decoder-validated word at default cost, as before. Admission to
  // the shared list is narrower: base words already exist on every device, so
  // only genuinely new short words are shared.
  x.engine->dict()->addWord(libime::PinyinDictionary::UserDict,reading,word);
  queueLearning(x,key);
  x.context->clear();x.context->setContextWords({});
  if(!x.context->type(std::string_view(reading)))throw std::runtime_error("learning input rejected");
  x.context->selectCustom(x.context->size(),word,std::string(encoded.begin(),encoded.end()));
  x.context->learn();x.context->clear();++x.generation;return 1;
 });
 return result?fm_save(s,user):0;
}
