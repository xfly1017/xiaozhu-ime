#include <jni.h>
#include "bridge.h"
#include <vector>
#include <string>
#include <string_view>
extern "C" size_t fm_phonetic_options(fm_session*,char*,size_t);
extern "C" size_t fm_candidate_pinyin(fm_session*,size_t,uint64_t,char*,size_t);
extern "C" int fm_android_context(fm_session*,const char*);
extern "C" int fm_android_learn(fm_session*,const char*,const char*,const char*);
extern "C" size_t fm_learning_export(const char*,char*,size_t);
extern "C" int fm_learning_merge(const char*,const char*);
extern "C" int fm_learning_forget(const char*,const char*,const char*);
namespace {
struct Utf{JNIEnv* e;jstring s;const char* value;Utf(JNIEnv* e,jstring s):e(e),s(s),value(e->GetStringUTFChars(s,nullptr)){}~Utf(){if(value)e->ReleaseStringUTFChars(s,value);}};
fm_session* session(jlong s){return reinterpret_cast<fm_session*>(s);}
void fail(JNIEnv* e){size_t n=fm_error(nullptr,0);std::vector<char>b(n);fm_error(b.data(),n);e->ThrowNew(e->FindClass("java/lang/IllegalStateException"),b.data());}
std::string text(fm_session*s,int field,size_t i=0){size_t n=fm_text(s,field,i,nullptr,0);if(!n)return {};std::vector<char>b(n);fm_text(s,field,i,b.data(),n);return b.data();}
jstring javaString(JNIEnv* e,const std::string&s){std::vector<jchar>v;for(size_t i=0;i<s.size();){unsigned char c=s[i++];uint32_t p=c;int n=0;if(c>=240){p=c&7;n=3;}else if(c>=224){p=c&15;n=2;}else if(c>=192){p=c&31;n=1;}while(n--&&i<s.size())p=(p<<6)|(static_cast<unsigned char>(s[i++])&63);if(p>65535){p-=65536;v.push_back(0xd800+(p>>10));v.push_back(0xdc00+(p&1023));}else v.push_back(p);}return e->NewString(v.data(),v.size());}
}
extern "C" JNIEXPORT jlong JNICALL Java_co_heyin_xiaozhu_ime_MatureInputCore_nativeCreate(JNIEnv*e,jclass,jstring d,jstring m,jstring u){Utf dict(e,d),model(e,m),user(e,u);auto*s=fm_create(dict.value,model.value,user.value);if(s&&!fm_set_correction(s,3)){fm_destroy(s);s=nullptr;}if(!s)fail(e);return reinterpret_cast<jlong>(s);}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_xiaozhu_ime_MatureInputCore_nativeDestroy(JNIEnv*,jclass,jlong s){fm_destroy(session(s));}
extern "C" JNIEXPORT jstring JNICALL Java_co_heyin_xiaozhu_ime_MatureInputCore_nativeExport(JNIEnv*e,jclass,jstring u){Utf user(e,u);size_t n=fm_learning_export(user.value,nullptr,0);if(!n){fail(e);return nullptr;}std::vector<char>b(n);if(fm_learning_export(user.value,b.data(),n)!=n){fail(e);return nullptr;}return javaString(e,std::string(b.data()));}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_xiaozhu_ime_MatureInputCore_nativeMerge(JNIEnv*e,jclass,jstring u,jstring d){Utf user(e,u),document(e,d);if(!fm_learning_merge(user.value,document.value))fail(e);}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_xiaozhu_ime_MatureInputCore_nativeForget(JNIEnv*e,jclass,jstring u,jstring w,jstring r){Utf user(e,u),word(e,w),reading(e,r);if(!fm_learning_forget(user.value,word.value,reading.value))fail(e);}
extern "C" JNIEXPORT void JNICALL Java_co_heyin_xiaozhu_ime_MatureInputCore_nativeLearn(JNIEnv*e,jclass,jlong s,jstring t,jstring p,jstring u){Utf text(e,t),spelling(e,p),user(e,u);if(!fm_android_learn(session(s),text.value,spelling.value,user.value))fail(e);}
extern "C" JNIEXPORT jobjectArray JNICALL Java_co_heyin_xiaozhu_ime_MatureInputCore_nativeQuery(JNIEnv*e,jclass,jlong value,jstring r,jstring c,jint limit){
 auto*s=session(value);Utf raw(e,r),context(e,c);
 if(!fm_clear(s)||!fm_android_context(s,context.value)||!fm_type(s,raw.value)){fail(e);return nullptr;}
 size_t n=fm_phonetic_options(s,nullptr,0);std::vector<char>options(n);if(!n||!fm_phonetic_options(s,options.data(),n)){fail(e);return nullptr;}
 std::vector<std::string>out{text(s,1),std::string(options.data())};auto generation=fm_generation(s);
 const size_t count=fm_count(s);
 std::vector<char> pinyin;
 for(size_t i=0;i<count && (out.size()-2)/4 < static_cast<size_t>(limit);++i){
   std::string word=text(s,3,i);if(word.find_first_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ")!=std::string::npos)continue;
   const size_t length=fm_candidate_pinyin(s,i,generation,nullptr,0);
   if(length<=1)continue;
   pinyin.resize(length);
   if(!fm_candidate_pinyin(s,i,generation,pinyin.data(),length))continue;
   const std::string_view reading(pinyin.data(),length-1);
   out.insert(out.end(),{word,std::string(reading),std::to_string(fm_candidate_end(s,i)),""});
 }
 auto result=e->NewObjectArray(out.size(),e->FindClass("java/lang/String"),nullptr);for(size_t i=0;i<out.size();++i){auto item=javaString(e,out[i]);e->SetObjectArrayElement(result,i,item);e->DeleteLocalRef(item);}return result;
}
