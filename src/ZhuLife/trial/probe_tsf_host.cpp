#include <windows.h>
#include <msctf.h>
#include <cstdio>
#include <atlbase.h>
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"uuid.lib")
static void pump(){
  auto end=GetTickCount64()+150;
  do {
    MSG m;
    while(PeekMessage(&m,nullptr,0,0,PM_REMOVE)){ TranslateMessage(&m); DispatchMessage(&m); }
    Sleep(5);
  }while(GetTickCount64()<end);
}
static int height(){
  int h=0;
  EnumThreadWindows(GetCurrentThreadId(),[](HWND w,LPARAM p)->BOOL{
    if(!IsWindowVisible(w))return TRUE;
    WCHAR name[100]={}; GetClassName(w,name,100);
    RECT b;GetWindowRect(w,&b);
    printf(" %ls %ldx%ld",name,b.right-b.left,b.bottom-b.top);
    if(!wcscmp(name,L"FocusCandidateWindowV2")) *reinterpret_cast<int*>(p)=b.bottom-b.top;
    return TRUE;
  },(LPARAM)&h);
  puts("");return h;
}
#define CHECK(expr) { HRESULT hr=(expr); if(FAILED(hr)){printf("line=%d hr=%lx\n",__LINE__,hr);return 2;} }
int main(){
  CoInitialize(nullptr);
  CComPtr<ITfThreadMgr> tm;
  CHECK(tm.CoCreateInstance(CLSID_TF_ThreadMgr));
  TfClientId id; CHECK(tm->Activate(&id));
  CComPtr<ITfInputProcessorProfileMgr> pm;
  CHECK(pm.CoCreateInstance(CLSID_TF_InputProcessorProfiles));
  GUID tip,profile;
  CLSIDFromString(L"{A3F4CDED-B1E9-41EE-9CA6-7B4D0DE6CB0A}",&tip);
  CLSIDFromString(L"{3D02CAB6-2B8E-4781-BA20-1C9267529467}",&profile);
  CHECK(pm->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR,0x804,tip,profile,nullptr,TF_IPPMF_FORPROCESS|TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE));
  HWND parent=CreateWindowExW(WS_EX_TOOLWINDOW,L"STATIC",L"",WS_POPUP,-10000,-10000,520,80,nullptr,nullptr,GetModuleHandle(nullptr),nullptr);
  HWND edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,0,0,500,50,parent,nullptr,GetModuleHandle(nullptr),nullptr);
  ShowWindow(parent,SW_SHOWNOACTIVATE);
  SetFocus(edit);pump();
  CComQIPtr<ITfKeystrokeMgr> keys(tm);
  CComPtr<ITfDocumentMgr> doc; tm->GetFocus(&doc);
  CComPtr<ITfContext> ctx; if(doc)doc->GetTop(&ctx);
  printf("focus=%d dll=%d doc=%d ctx=%d\n",GetFocus()==edit,!!GetModuleHandle(L"weaselx64.dll"),!!doc,!!ctx);
  if(!ctx){
    doc.Release();CHECK(tm->CreateDocumentMgr(&doc));
    TfEditCookie cookie;
    CHECK(doc->CreateContext(id,0,nullptr,&ctx,&cookie));
    CHECK(doc->Push(ctx));CHECK(tm->SetFocus(doc));pump();
  }
  auto send=[&](UINT v){
    BOOL eaten=FALSE; LPARAM flags=1|(MapVirtualKey(v,MAPVK_VK_TO_VSC)<<16);
    if(v==VK_PRIOR||v==VK_NEXT)flags|=1<<24;
    auto hr=keys->TestKeyDown(v,flags,&eaten);
    printf("hr=%lx ",hr);
    if(eaten)keys->KeyDown(v,flags,&eaten);
    printf("vk=%u eaten=%d",v,eaten);pump();
    flags|=0xc0000000;
    keys->TestKeyUp(v,flags,&eaten);
    if(eaten)keys->KeyUp(v,flags,&eaten);
    pump();return height();
  };
  int a=0;for(char c:std::string("NIHAO"))a=send(c);
  int b=send(VK_PRIOR),c=send(VK_PRIOR);
  send(VK_ESCAPE);
  DestroyWindow(edit);tm->Deactivate();
  return a>0 && b>a && c==a?0:3;
}
