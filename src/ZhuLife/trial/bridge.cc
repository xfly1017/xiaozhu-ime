#ifndef HOST_CHECK
#include <jni.h>
#endif
#include <rime_api.h>
#include "t9_processor.h"
#include "t9_pinyin_map.h"
#include <algorithm>
#include <vector>
#include <string>
using namespace std;
namespace {
auto api = rime_get_api();
RimeSessionId sid{};
string dir;
vector<string> partial, options;
vector<string> readings;
vector<string> beforePick;
string pending;
vector<pair<string,string>> words;

string preview(const string& raw) {
    static const string keys="22233344455566677778889999";
    string input, result;
    for(char c:raw) if(c!='\'' && c!=' ') input+=c;
    size_t used=0;
    bool skip=false;
    if(!words.empty()) for(char c:words.front().second) {
        if(used==input.size()) break;
        if(c==' ' || c=='\'') {
            skip=false;
            if(!result.empty() && result.back()!=' ') result+=' ';
            continue;
        }
        if(skip) continue;
        if(c<'a'||c>'z'||(input[used]!=c && input[used]!=keys[c-'a'])) {
            if(result.empty() || result.back()==' ') break;
            skip=true;
            continue;
        }
        result+=c;
        ++used;
    }
    while(used<input.size()) {
        if(!result.empty() && result.back()!=' ') result+=' ';
        auto start=used;
        if(input[used]>='2' && input[used]<='9'){
            while(used<input.size() && input[used]>='2' && input[used]<='9') ++used;
            auto tail=input.substr(start,used-start);
            for(const auto& syllable:rime::T9PinyinMap::Instance().GreedySplit(tail)){
                if(!result.empty() && result.back()!=' ') result+=' ';
                result+=syllable.pinyin;
            }
        } else {
            while(used<input.size() && (input[used]<'2'||input[used]>'9')) ++used;
            result+=input.substr(start,used-start);
        }
    }
    return result;
}

bool reset() {
    if (sid) api->destroy_session(sid);
    partial.clear();
    beforePick.clear();
    readings.clear();
    pending.clear();
    sid = api->create_session();
    return sid && api->select_schema(sid,"t9") && rime::T9ProcessorRequire();
}
string run(int key, const string& path, bool expanded) {
    if (!dir.size()) {
        dir = path;
        RIME_STRUCT(RimeTraits, traits);
        traits.shared_data_dir = traits.user_data_dir = dir.c_str();
        traits.app_name = "rime.trial";
        traits.min_log_level = 2;
        traits.log_dir = dir.c_str();
        api->setup(&traits);
#ifdef HOST_CHECK
        api->deployer_initialize(&traits);
#endif
        api->initialize(&traits);
    }
    if (!key && !reset()) return "!无法打开九键方案";
    auto p = rime::T9ProcessorRequire();
    if (!p || !sid) return "!插件未加载";
    string commit;
    if(key==21 || key==22 || key==23) {
        bool valid=key!=22 && !pending.empty();
        string py;
        for(auto& part:readings){
            if(part.empty() || part.find_first_not_of("abcdefghijklmnopqrstuvwxyz '")!=string::npos)valid=false;
            if(!py.empty())py+=" ";
            py+=part;
        }
        bool learned=valid && p->MemorizeEntry(pending,py);
        string receipt=learned && key==23 ? pending+"\t"+py : "";
        if(!reset())return "!重置失败";
        if(!receipt.empty())return receipt;
        return learned?"1":"0";
    }
    if(!pending.empty())return "!等待上屏确认";
    if (key>=2 && key<=9) {
        api->process_key(sid,'0'+key,0);
    } else if (key==1) {
        api->process_key(sid,0xff08,0);
        int n=p->GetAndConsumeUndoneRightCommitCount();
        string restore;
        while(n-->0 && !partial.empty()){
            restore=beforePick.back();
            beforePick.pop_back();
            partial.pop_back();
            readings.pop_back();
        }
        // After reselecting a syllable, the plugin may undo both choices together.
        auto split=restore.find('\'');
        if(split!=string::npos && split>0 && restore.find_first_not_of("23456789",split+1)==string::npos){
            auto syllable=restore.substr(0,split);
            if(syllable.find_first_not_of("abcdefghijklmnopqrstuvwxyz")==string::npos){
                string digits;
                for(char ch:syllable)digits+="22233344455566677778889999"[ch-'a'];
                p->FlushRimeInput();
                if(digits+restore.substr(split+1)==api->get_input(sid))
                    p->SelectPinyinDirect(syllable,static_cast<int>(split));
            }
        }
    } else if (key>=1000) {
        auto [text,py]=words.at(key-1000);
        int len=0;
        for(unsigned char c:text) if((c&192)!=128) ++len;
        beforePick.emplace_back(api->get_input(sid));
        bool full=p->SelectCandidate(py,text,len);
        partial.push_back(text);
        readings.push_back(py);
        p->FlushRimeInput();
        if(full) {
            for(auto& s:partial) commit+=s;
            pending=commit;
            return commit+"\n\n\n\n";
        } else {
            auto tail=p->GetRemainingDigits();
            if(tail.empty() || !api->set_input(sid,tail.c_str())) return "!剩余数字同步失败";
        }
    } else if(key>=100) {
        auto s=options.at(key-100);
        auto pos=s.find('|');
        p->SelectPinyinDirect(s.substr(0,pos),stoi(s.substr(pos+1)));
    }
    p->FlushRimeInput();
    string raw=api->get_input(sid);
    string result=commit+"\n";
    for(auto& s:partial) result+=s;
    result+="\n"+raw;
    auto previewPos=result.size();
    result+="\n";
    options.clear();
    words.clear();
    if(raw.empty()) return result+"\n";
    // GetRemainingDigits includes confirmed syllables, e.g. yin'94664.
    rime::LeftPanelStateData panel{};
    p->GetLeftPanelState(panel);
    p->GetFirstSyllableOptions(panel.panel_digits,64,options);
    for(auto& s:options) result+=s.substr(0,s.find('|'))+" ";
    result+="\n";
    RimeCandidateListIterator it{};
    if(api->candidate_list_begin(sid,&it)) {
        while((expanded || words.size()<24) && api->candidate_list_next(&it) && it.index<250) {
            string text=it.candidate.text;
            if(text.find_first_of("\t\n")!=string::npos || text.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyz' ")==string::npos) continue;
            string py=it.candidate.comment?it.candidate.comment:"";
            words.emplace_back(text,py);
            result+=text+"\n";
        }
        api->candidate_list_end(&it);
    }
    result.insert(previewPos,"\t"+preview(raw));
    return result;
}
}
#ifdef HOST_CHECK
extern "C" __declspec(dllexport) int remove_probe(const char* text,const char* reading){
    RimeCandidateListIterator it{};
    if(!api->candidate_list_begin(sid,&it))return 0;
    int index=-1;
    while(api->candidate_list_next(&it) && it.index<250){
        if(it.candidate.comment && string(it.candidate.text)==text &&
           string(it.candidate.comment)==reading){
            index=it.index;
            break;
        }
    }
    api->candidate_list_end(&it);
    return index>=0 && api->delete_candidate(sid,index);
}
extern "C" __declspec(dllexport) int sync_probe(){
    api->destroy_session(sid);
    sid=0;
    int ok=api->sync_user_data();
    api->join_maintenance_thread();
    return ok;
}
extern "C" __declspec(dllexport) const char* probe(int key,const char* path) {
    static string result;
    result=run(key,path,true);
    return result.c_str();
}
extern "C" __declspec(dllexport) void finish(){if(sid)api->destroy_session(sid);api->finalize();}
#else
extern "C" JNIEXPORT jboolean JNICALL Java_co_heyin_trial_Main_applyWord(
        JNIEnv* env,jclass,jstring text,jstring code,jboolean active) {
    if(!sid || !partial.empty() || !pending.empty())return false;
    const char* raw=api->get_input(sid);
    if(!raw || *raw)return false;
    auto p=rime::T9ProcessorRequire();
    if(!p)return false;
    auto word=env->GetStringUTFChars(text,nullptr);
    if(!word)return false;
    auto py=env->GetStringUTFChars(code,nullptr);
    bool ok=false;
    if(py){
        try { ok=active?p->MemorizeEntry(word,py):p->ForgetEntry(word,py); }
        catch(...) { ok=false; }
        env->ReleaseStringUTFChars(code,py);
    }
    env->ReleaseStringUTFChars(text,word);
    return ok;
}
extern "C" JNIEXPORT jboolean JNICALL Java_co_heyin_trial_Main_applyLearned(
        JNIEnv* env,jclass,jstring text,jstring code,jboolean active,jint strength) {
    if(!sid || !partial.empty() || !pending.empty())return false;
    const char* raw=api->get_input(sid);
    if(!raw || *raw)return false;
    auto p=rime::T9ProcessorRequire();
    if(!p)return false;
    auto word=env->GetStringUTFChars(text,nullptr);
    if(!word)return false;
    auto py=env->GetStringUTFChars(code,nullptr);
    bool ok=false;
    if(py){
        int level=active ? std::max(1,std::min(strength,8)) : 1;
        try {
            ok=!active ? p->ForgetEntry(word,py) : true;
            for(int i=0; ok && active && i<level; ++i) ok=p->MemorizeEntry(word,py);
        }
        catch(...) { ok=false; }
        env->ReleaseStringUTFChars(code,py);
    }
    env->ReleaseStringUTFChars(text,word);
    return ok;
}
extern "C" JNIEXPORT jbyteArray JNICALL Java_co_heyin_trial_Main_step(JNIEnv* env,jclass,jint key,jstring path,jboolean expanded) {
    auto chars=env->GetStringUTFChars(path,nullptr);
    string s;
    try { s=run(key,chars,expanded); } catch(...) { s="!输入异常，请清空重试"; }
    env->ReleaseStringUTFChars(path,chars);
    auto bytes=env->NewByteArray(s.size());
    env->SetByteArrayRegion(bytes,0,s.size(),reinterpret_cast<const jbyte*>(s.data()));
    return bytes;
}
#endif
