#include <jni.h>
#include "bridge.h"
#include <string>
#include <vector>
#include <algorithm>
extern "C" size_t fm_candidate_pinyin(fm_session*,size_t,uint64_t,char*,size_t);
extern "C" size_t fm_phonetic_options(fm_session*,char*,size_t);
extern "C" int fm_confirm_phonetic(fm_session*,size_t,size_t,const char*,uint64_t);
namespace {
struct Utf { JNIEnv* env; jstring source; const char* value; Utf(JNIEnv* e,jstring s):env(e),source(s),value(e->GetStringUTFChars(s,nullptr)){} ~Utf(){if(value)env->ReleaseStringUTFChars(source,value);} };
fm_session* ptr(jlong value){return reinterpret_cast<fm_session*>(value);}
void fail(JNIEnv* env){size_t n=fm_error(nullptr,0);std::vector<char> out(n);fm_error(out.data(),n);env->ThrowNew(env->FindClass("java/lang/IllegalStateException"),out.data());}
jstring utf16(JNIEnv* env,const std::string& text){
  std::vector<jchar> result;
  for(size_t i=0;i<text.size();) {
    unsigned char first=text[i++];uint32_t point=first;int extra=0;
    if(first>=0xf0){point=first&7;extra=3;}else if(first>=0xe0){point=first&15;extra=2;}else if(first>=0xc0){point=first&31;extra=1;}
    for(int k=0;k<extra&&i<text.size();++k)point=(point<<6)|(static_cast<unsigned char>(text[i++])&63);
    if(point>0xffff){point-=0x10000;result.push_back(0xd800+(point>>10));result.push_back(0xdc00+(point&1023));}else result.push_back(point);
  }
  return env->NewString(result.data(),result.size());
}
std::string text(fm_session* s,int field,size_t index=0){size_t n=fm_text(s,field,index,nullptr,0);std::vector<char> b(n);if(!n||!fm_text(s,field,index,b.data(),n))return {};return b.data();}
}
extern "C" JNIEXPORT jlong JNICALL Java_co_heyin_focusime_prototype_MainActivity_create(JNIEnv* e,jclass,jstring d,jstring m,jstring u){Utf dict(e,d),model(e,m),user(e,u);auto* s=fm_create(dict.value,model.value,user.value);if(!s)fail(e);return reinterpret_cast<jlong>(s);}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_focusime_prototype_MainActivity_destroy(JNIEnv*,jclass,jlong s){fm_destroy(ptr(s));}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_focusime_prototype_MainActivity_type(JNIEnv* e,jclass,jlong s,jstring k){Utf keys(e,k);if(!fm_type(ptr(s),keys.value))fail(e);}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_focusime_prototype_MainActivity_clear(JNIEnv* e,jclass,jlong s){if(!fm_clear(ptr(s)))fail(e);}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_focusime_prototype_MainActivity_backspace(JNIEnv* e,jclass,jlong s){if(!fm_backspace(ptr(s)))fail(e);}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_focusime_prototype_MainActivity_mode(JNIEnv* e,jclass,jlong s,jboolean nine){if(!fm_set_correction(ptr(s),nine?3:2))fail(e);}
extern "C" JNIEXPORT jstring JNICALL Java_co_heyin_focusime_prototype_MainActivity_select(JNIEnv* e,jclass,jlong s,jint index,jlong generation,jboolean learn,jstring directory){
  auto* session=ptr(s);
  if(!fm_select(session,index,generation)){fail(e);return nullptr;}
  std::string committed;
  if(fm_complete(session)){
    committed=text(session,2);
    if(!fm_ack_commit(session,learn)){fail(e);return nullptr;}
    if(learn){Utf user(e,directory);if(!fm_save(session,user.value)){fail(e);return nullptr;}}
  }
  return utf16(e,committed);
}
extern "C" JNIEXPORT jstring JNICALL Java_co_heyin_focusime_prototype_MainActivity_prepare(JNIEnv* e,jclass,jlong s,jint index,jlong generation){
  auto* session=ptr(s);
  if(!fm_select(session,index,generation)){fail(e);return nullptr;}
  return utf16(e,fm_complete(session)?text(session,2):std::string{});
}
extern "C" JNIEXPORT jstring JNICALL Java_co_heyin_focusime_prototype_MainActivity_pending(JNIEnv* e,jclass,jlong s){
  return utf16(e,fm_complete(ptr(s))?text(ptr(s),2):std::string{});
}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_focusime_prototype_MainActivity_acknowledge(JNIEnv* e,jclass,jlong s,jboolean learn,jstring directory){
  if(!fm_ack_commit(ptr(s),learn)){fail(e);return;}
  if(learn){Utf user(e,directory);if(!fm_save(ptr(s),user.value))fail(e);}
}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_focusime_prototype_MainActivity_confirm(JNIEnv* e,jclass,jlong s,jint begin,jint end,jstring spelling,jlong generation){
  Utf value(e,spelling);if(!fm_confirm_phonetic(ptr(s),begin,end,value.value,generation))fail(e);
}
extern "C" JNIEXPORT jobjectArray JNICALL Java_co_heyin_focusime_prototype_MainActivity_snapshot(JNIEnv* e,jclass,jlong s){
  auto* session=ptr(s);uint64_t generation=fm_generation(session);
  std::vector<std::string> values{text(session,0),text(session,1),text(session,2),std::to_string(generation)};
  for(size_t i=0;i<std::min(size_t(48),fm_count(session));++i){
    size_t n=fm_candidate_pinyin(session,i,generation,nullptr,0);std::vector<char>b(n);
    if(!n||!fm_candidate_pinyin(session,i,generation,b.data(),n)){fail(e);return nullptr;}
    values.insert(values.end(),{std::to_string(i),text(session,3,i),std::string(b.data()),std::to_string(fm_candidate_end(session,i))});
  }
  size_t length=fm_phonetic_options(session,nullptr,0);std::vector<char> options(length);
  if(!length||!fm_phonetic_options(session,options.data(),length)){fail(e);return nullptr;}
  values.insert(values.end(),{"-1","",std::string(options.data()),""});
  auto result=e->NewObjectArray(values.size(),e->FindClass("java/lang/String"),nullptr);
  for(size_t i=0;i<values.size();++i){jstring item=utf16(e,values[i]);e->SetObjectArrayElement(result,i,item);e->DeleteLocalRef(item);}
  return result;
}
