#include <windows.h>
#include <atlbase.h>
#include <atlstr.h>
#include <iostream>
#include <map>
#include <WeaselIPC.h>
#include "ClassicCandidates.h"
int main(int argc, char** argv){
  if (argc==2 && std::string(argv[1])=="--offline") {
    weasel::Client client;
    ClassicCandidates c;
    if (!c.Create(GetModuleHandle(nullptr),nullptr)) return 3;
    auto batch=[](int start, int end) {
      weasel::Context ctx;
      ctx.preedit.str=L"qishi";
      ctx.cinfo.currentPage=0;
      ctx.cinfo.is_last_page=end==119;
      for(int i=start;i<end;++i) {
        ctx.cinfo.candies.emplace_back();
        ctx.cinfo.candies.back().str=std::to_wstring(i+1);
      }
      return ctx;
    };
    c.Update(client,batch(0,5));
    c.window.Show(true);
    if (c.model.size()!=5) return 5;
    int calls=0;
    c.window.load_more=[&](){
      if(!c.more) return;
      int start=calls++*30;
      c.AcceptBatch(batch(start,(std::min)(start+30,119)));
    };
    size_t picked=999;
    c.pick=[&](size_t n){ picked=n; };
    int presses = 0;
    c.keyboardPick = [&](size_t n){ ++presses; picked=n; };
    for(int i=0;i<40;++i) {
      c.Key(VK_DOWN,false);
      auto index=c.window.highlighted();
      c.Key('1',false);
      if (picked!=index) return 6;
      picked = 999;
      if (!c.Key(VK_NUMPAD1,false) || !c.Key(VK_NUMPAD1,true) ||
          picked != index || presses != 2*(i+1)) return 8;
    }
    std::cout<<"batches="<<calls<<" total="<<c.model.size()<<" last row starts at "<<picked<<std::endl;
    if(calls!=4 || c.model.size()!=119 || picked<113) return 7;
    for(int i=0;i<40;++i) c.Key(VK_UP,false);
    if(c.window.highlighted()!=0 || c.window.expanded()) return 8;
    return 0;
  }
  weasel::Client client;
  if(!client.Connect()) return 2;
  client.StartSession();
  ClassicCandidates c;
  if(!c.Create(GetModuleHandle(nullptr),nullptr)) return 3;
  size_t picked=999;
  c.pick=[&](size_t n){ picked=n; };
  weasel::Status status;
  auto key=[&](int code,int mask=0){
    weasel::Context ctx;
    weasel::Config config;
    std::wstring commit;
    weasel::ResponseParser p(&commit,&ctx,&status,&config);
    client.ProcessKeyEvent(weasel::KeyEvent(code,mask));
    if(!client.GetResponseData(std::ref(p)) || !commit.empty() || ctx.cinfo.empty()) return false;
    c.Update(client,ctx);
    c.window.Show(true);
    std::cout<<"schema="<<std::string(status.schema_id.begin(),status.schema_id.end())
             <<" page="<<ctx.cinfo.currentPage<<" count="<<c.model.size()<<std::endl;
    return status.schema_id==L"rime_ice";
  };
  auto rows=[&](int limit){
    RECT b{},r{};
    GetWindowRect(c.window.handle(),&b);
    std::map<int,int> lines;
    for(size_t i=0;i<c.model.size();++i)
      if(c.window.CandidateRect(i,&r) && ++lines[r.top]>limit) return -1;
    std::cout<<b.right-b.left<<"x"<<b.bottom-b.top<<" rows="<<lines.size()<<std::endl;
    if(b.right-b.left!=MulDiv(570,c.window.dpi(),96)) return -2;
    return (int)lines.size();
  };
  bool ok=true;
  for(char ch:std::string("nihao")) ok=key(ch)&&ok;
  ok=key('o',1<<14)&&ok;
  ok=rows(9)==1 && ok;
  auto step=[&](UINT key,size_t row){
    bool down=c.Key(key,false);
    bool up=c.Key(key,true);
    std::cout<<"key="<<key<<" row="<<c.window.active_row()<<std::endl;
    if(!down || !up || c.window.active_row()!=row || c.window.expanded()!=(row!=0)) ok=false;
  };
  step(VK_PRIOR,0);
  step(VK_NEXT,1);
  step(VK_DOWN,2);
  step(VK_PRIOR,1);
  ok=rows(6)==5 && ok;
  RECT rc{};
  auto idx=c.window.highlighted();
  c.Key('1',false);
  ok=ok && idx>0 && picked==idx && c.window.CandidateRect(idx,&rc);
  picked=999;
  c.window.PickAtPoint({rc.left+1,rc.top+1});
  std::cout<<"numeric="<<idx<<" click="<<picked<<std::endl;
  ok=ok && picked==idx;
  step(VK_UP,0);
  ok=rows(9)==1 && ok;
  step(VK_DOWN,1);
  step(VK_NEXT,2);
  step(VK_UP,1);
  ok=rows(6)>1 && ok;
  step(VK_PRIOR,0);
  ok=rows(9)==1 && ok;
  c.Reset();
  client.ClearComposition();
  for (char ch : std::string("qishi")) ok = key(ch) && ok;
  ok = ok && c.model.size() == 6;
  for (int n=0;n<12 && c.model.size()<=30;++n) c.Key(VK_DOWN,false);
  std::cout<<"qishi lazy count="<<c.model.size()<<std::endl;
  ok = ok && c.model.size()>30 && c.window.active_row()>1;
  c.Reset();
  client.ClearComposition();
  for (char ch : std::string("tongshi")) ok = key(ch) && ok;
  RECT sixth{};
  bool visible=c.model.size()==6 && c.window.CandidateRect(5,&sixth);
  picked=999;
  c.Key('6',false);
  ok=ok && visible && picked==5;
  std::cout<<"tongshi sixth visible="<<visible<<" numeric="<<picked<<std::endl;
  if (visible) {
    picked=999;
    c.window.PickAtPoint({sixth.left+1,sixth.top+1});
    ok=ok && picked==5;
    std::cout<<"sixth click="<<picked<<" right="<<sixth.right<<std::endl;
  }
  c.Reset();
  client.ClearComposition();
  client.EndSession();
  client.Disconnect();
  return ok?0:4;
}
