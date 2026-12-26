#include "bridge.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" size_t fm_candidate_pinyin(fm_session*,size_t,uint64_t,char*,size_t);
std::string read(fm_session* s,int field,size_t i=0) {
  size_t n=fm_text(s,field,i,nullptr,0);
  if(!n) throw std::runtime_error("read failed");
  std::vector<char> out(n); fm_text(s,field,i,out.data(),out.size()); return out.data();
}
std::string pinyin(fm_session* s,size_t i) {
  auto generation=fm_generation(s);
  size_t n=fm_candidate_pinyin(s,i,generation,nullptr,0);
  if(!n) throw std::runtime_error("pinyin failed");
  std::vector<char> out(n); fm_candidate_pinyin(s,i,generation,out.data(),out.size()); return out.data();
}
std::string digits(const std::string& spelling) {
  const char* keys="22233344455566677778889999";
  std::string result;
  for(char ch:spelling) if(ch>='a'&&ch<='z')result+=keys[ch-'a'];
  return result;
}
int main(int argc,char** argv) {
  if(argc!=4)return 2;
  fm_session* s=nullptr;
  int passed=0,failed=0;
  auto check=[&](const char* name,bool ok){
    std::cout<<"CHECK\t"<<name<<"\t"<<(ok?"PASS":"FAIL")<<"\n";
    ok?++passed:++failed;
  };
  try {
    s=fm_create(argv[1],argv[2],nullptr);
    if(!s||!fm_set_correction(s,3))throw std::runtime_error("create failed");
    for(const auto& raw:std::vector<std::string>{"74494664","74494664426","64426","5468426842674","24542674264","94664486736"}) {
      fm_clear(s); auto began=std::chrono::steady_clock::now();
      if(!fm_type(s,raw.c_str()))throw std::runtime_error("type failed");
      const auto micros=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-began).count();
      bool aligned=true;
      for(size_t i=0;i<fm_count(s);++i)
        aligned=aligned&&digits(pinyin(s,i))==raw.substr(0,fm_candidate_end(s,i));
      check("complete-reading-key-alignment",aligned&&fm_count(s)>0);
      std::cout<<"SAMPLE\t"<<raw<<"\t"<<read(s,1)<<"\t"<<read(s,3)<<"\t"<<micros<<"\n";
    }
    fm_clear(s);
    const std::string raw="74494664426";
    for(char key:raw) { std::string one(1,key); fm_type(s,one.c_str()); check("append-preedit-roundtrip",digits(read(s,1))==read(s,0)); }
    for(size_t i=0;i<raw.size();++i) { fm_backspace(s); check("delete-preedit-roundtrip",digits(read(s,1))==read(s,0)); }
    for(int repetition=0;repetition<5;++repetition) {
      fm_clear(s); fm_type(s,"74494664");
      size_t index=0;
      for(;index<fm_count(s)&&read(s,3,index)!="师兄";++index){}
      if(index==fm_count(s)||!fm_select(s,index,fm_generation(s))||!fm_ack_commit(s,1))
        throw std::runtime_error("learning failed");
    }
    if(!fm_save(s,argv[3]))throw std::runtime_error("save failed");
    fm_destroy(s); s=fm_create(argv[1],argv[2],argv[3]);
    if(!s||!fm_set_correction(s,3)||!fm_type(s,"74494664426"))throw std::runtime_error("reload failed");
    check("learning-extension-after-reload",read(s,3)=="师兄好"&&read(s,1)=="shi xiong hao");
    std::cout<<"LEARNED\t"<<read(s,1)<<"\t"<<read(s,3)<<"\n";
    fm_destroy(s); s=nullptr;
    std::cout<<"RESULT\t"<<passed<<"\t"<<failed<<"\n";
    return failed?1:0;
  }catch(const std::exception& error){
    if(s)fm_destroy(s);
    std::cerr<<error.what()<<"\n";return 3;
  }
}
