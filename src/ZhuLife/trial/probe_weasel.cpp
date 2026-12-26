#include <windows.h>
#include <atlbase.h>
#include <atlstr.h>
#include <iostream>
#include <WeaselIPC.h>
#include <ResponseParser.h>
#include <WeaselUI.h>
#include <wtl/atlapp.h>
#include <gdiplus.h>
CAppModule _Module;
#pragma comment(lib,"WeaselUI.lib")
#pragma comment(lib,"gdiplus.lib")
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"usp10.lib")
#pragma comment(lib,"imm32.lib")
int main() {
  CoInitialize(nullptr);
  Gdiplus::GdiplusStartupInput input;
  ULONG_PTR token;
  Gdiplus::GdiplusStartup(&token,&input,nullptr);
  _Module.Init(nullptr,GetModuleHandle(nullptr));
  weasel::UI ui;
  weasel::Client client;
  if (!client.Connect()) { std::cout<<"connect failed"<<std::endl; return 2; }
  client.StartSession();
  weasel::Config config;
  weasel::Status status;
  weasel::Context init;
  std::wstring tmp;
  weasel::ResponseParser startup(&tmp,&init,&status,&config,&ui.style());
  client.GetResponseData(std::ref(startup));
  if (!client.Echo()) return 5;
  std::cout<<"font="<<ui.style().font_point<<" layout="<<ui.style().layout_type<<std::endl;
  ui.style().client_caps |= weasel::INLINE_PREEDIT_CAPABLE;
  int action=0;
  ui.SetUICallBack([&](size_t* sel,size_t*,bool* next,bool* scroll) {
    if(sel) action=100+int(*sel);
    else if(next) action=scroll?3:(*next?2:1);
  });
  ui.Create(nullptr);
  auto click=[&](int x,int y) {
    HWND panel=nullptr;
    EnumThreadWindows(GetCurrentThreadId(),[](HWND h,LPARAM p)->BOOL{
      RECT b; GetWindowRect(h,&b);
      if(b.right-b.left>300) *reinterpret_cast<HWND*>(p)=h;
      return TRUE;
    },reinterpret_cast<LPARAM>(&panel));
    if (!panel) return -1;
    RECT b; GetClientRect(panel,&b);
    double scale=b.right/574.0;
    LPARAM pos=MAKELPARAM(int(x*scale),int(y*scale));
    action=0;
    SendMessage(panel,WM_LBUTTONDOWN,MK_LBUTTON,pos);
    SendMessage(panel,WM_LBUTTONUP,0,pos);
    std::cout<<"click "<<x<<","<<y<<" action="<<action<<std::endl;
    return action;
  };
  auto key = [&](int code,int mask=0) {
    weasel::Context ctx;
    std::wstring commit;
    bool handled=client.ProcessKeyEvent(weasel::KeyEvent(code,mask));
    weasel::ResponseParser parser(&commit,&ctx,&status,&config,&ui.style());
    bool parsed=client.GetResponseData([&](LPWSTR data,DWORD len) {
      std::wstring s(data,wcsnlen_s(data,len));
      return parser(data,len);
    });
    ui.Update(ctx,status);
    std::cout<<code<<" mask="<<mask<<" page="<<ctx.cinfo.currentPage<<" count="<<ui.ctx().cinfo.candies.size();
    EnumThreadWindows(GetCurrentThreadId(),[](HWND w,LPARAM)->BOOL{
      RECT b;GetWindowRect(w,&b); std::cout<<" "<<b.right-b.left<<"x"<<b.bottom-b.top; return TRUE;
    },0);
    std::cout<<std::endl;
    return ctx.cinfo.candies;
  };
  for (char c : std::string("niha")) key(c);
  auto a=key('o'), b=key(0xff55);
  key(0xff55,1<<14);
  bool checks=click(549,24)==3 && click(520,24)==2 && click(23,70)>=105;
  auto c=key(0xff55);
  key(0xff56); key(0xff56,1<<14);
  checks=checks && ui.ctx().cinfo.currentPage==1 && click(491,24)==1;
  client.ClearComposition();
  client.EndSession();
  client.Disconnect();
  if(!checks) return 6;
  std::cout << a.size() << " -> " << b.size() << " -> " << c.size() << std::endl;
  if(a.empty() || a.size()!=c.size() || b.size()<=a.size() || b.size()>30) return 3;
  for(size_t i=0;i<a.size();i++)
    if(a[i].str!=b[i].str || a[i].str!=c[i].str) return 4;
  return 0;
}
