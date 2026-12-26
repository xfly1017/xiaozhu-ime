#include <windows.h>
#include <msctf.h>

#include <cstdio>
#include <string>

#include "tsf/FocusGuids.h"

using GetClassObject = HRESULT(__stdcall*)(REFCLSID, REFIID, void**);
using CanUnloadNow = HRESULT(__stdcall*)();

int main(int argc, char** argv) {
  if (argc > 1 && std::string(argv[1]) == "--registered") {
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initialized)) {
      std::printf("CoInitializeEx failed: 0x%08lx\n",
                  static_cast<unsigned long>(initialized));
      return 10;
    }
    ITfTextInputProcessorEx* registered = nullptr;
    const HRESULT result = CoCreateInstance(
        focus::kClsidTip, nullptr, CLSCTX_INPROC_SERVER,
        IID_ITfTextInputProcessorEx,
        reinterpret_cast<void**>(&registered));
    std::printf("CoCreateInstance: 0x%08lx\n",
                static_cast<unsigned long>(result));
    if (registered != nullptr) registered->Release();
    CoUninitialize();
    return SUCCEEDED(result) && registered != nullptr ? 0 : 11;
  }
  HMODULE module = LoadLibraryW(L"focus_tsf.dll");
  if (module == nullptr) return 1;
  wchar_t module_path[MAX_PATH] = {};
  const DWORD module_length = GetModuleFileNameW(module, module_path, MAX_PATH);
  if (module_length == 0 || module_length >= MAX_PATH) {
    FreeLibrary(module);
    return 9;
  }
  std::wstring resource_dir(module_path);
  resource_dir.resize(resource_dir.find_last_of(L"\\/"));
  resource_dir += L"\\resources\\share\\";
  if (GetFileAttributesW((resource_dir + L"focus_aosp.dict.yaml").c_str()) ==
          INVALID_FILE_ATTRIBUTES ||
      GetFileAttributesW((resource_dir + L"focus_general.dict.yaml").c_str()) ==
          INVALID_FILE_ATTRIBUTES ||
      GetFileAttributesW((resource_dir + L"focus_shared.dict.yaml").c_str()) ==
          INVALID_FILE_ATTRIBUTES
#if !FOCUS_USE_MOBILE_CORE
      || GetFileAttributesW((resource_dir + L"default.yaml").c_str()) ==
             INVALID_FILE_ATTRIBUTES
      || GetFileAttributesW((resource_dir + L"focus.schema.yaml").c_str()) ==
             INVALID_FILE_ATTRIBUTES
#endif
      ) {
    FreeLibrary(module);
    return 9;
  }
  const auto get_class = reinterpret_cast<GetClassObject>(
      GetProcAddress(module, "DllGetClassObject"));
  const auto can_unload = reinterpret_cast<CanUnloadNow>(
      GetProcAddress(module, "DllCanUnloadNow"));
  if (get_class == nullptr || can_unload == nullptr || can_unload() != S_OK) {
    FreeLibrary(module);
    return 2;
  }

  IClassFactory* factory = nullptr;
  if (FAILED(get_class(focus::kClsidTip, IID_IClassFactory,
                       reinterpret_cast<void**>(&factory))) ||
      factory == nullptr || can_unload() != S_FALSE) {
    FreeLibrary(module);
    return 3;
  }
  ITfTextInputProcessorEx* processor = nullptr;
  if (FAILED(factory->CreateInstance(nullptr, IID_ITfTextInputProcessorEx,
                                     reinterpret_cast<void**>(&processor))) ||
      processor == nullptr) {
    factory->Release();
    FreeLibrary(module);
    return 4;
  }

  const IID* interfaces[] = {&IID_ITfTextInputProcessor,
                             &IID_ITfKeyEventSink,
                             &IID_ITfThreadMgrEventSink,
                             &IID_ITfCompositionSink};
  for (const IID* iid : interfaces) {
    IUnknown* queried = nullptr;
    if (FAILED(processor->QueryInterface(*iid,
                                        reinterpret_cast<void**>(&queried))) ||
        queried == nullptr) {
      processor->Release();
      factory->Release();
      FreeLibrary(module);
      return 5;
    }
    IUnknown* identity = nullptr;
    if (FAILED(queried->QueryInterface(IID_IUnknown,
                                       reinterpret_cast<void**>(&identity))) ||
        identity != static_cast<IUnknown*>(processor)) {
      if (identity != nullptr) identity->Release();
      queried->Release();
      processor->Release();
      factory->Release();
      FreeLibrary(module);
      return 6;
    }
    identity->Release();
    queried->Release();
  }

  ITfKeyEventSink* keys = nullptr;
  processor->QueryInterface(IID_ITfKeyEventSink,
                            reinterpret_cast<void**>(&keys));
  BOOL eaten = TRUE;
  const HRESULT test_result = keys->OnTestKeyDown(nullptr, 'N', 0, &eaten);
  const bool ordinary_key_passed = !eaten;
  bool shift_ok = true;
  for (WPARAM shift : {WPARAM(VK_SHIFT), WPARAM(VK_LSHIFT), WPARAM(VK_RSHIFT)}) {
    shift_ok &= SUCCEEDED(keys->OnKeyDown(nullptr, shift, 0, &eaten)) && eaten;
    shift_ok &= SUCCEEDED(keys->OnKeyUp(nullptr, shift, 0, &eaten)) && eaten;
    keys->OnKeyDown(nullptr, shift, 0, &eaten);
    keys->OnKeyDown(nullptr, 'A', 0, &eaten);
    keys->OnKeyDown(nullptr, shift, 1L << 30, &eaten);
    keys->OnKeyUp(nullptr, shift, 0, &eaten);
    shift_ok &= !eaten;
    eaten = FALSE;
    shift_ok &= SUCCEEDED(keys->OnTestKeyDown(nullptr, shift, 0, &eaten)) && eaten;
    shift_ok &= SUCCEEDED(keys->OnKeyDown(nullptr, shift, 0, &eaten)) && eaten;
    shift_ok &= SUCCEEDED(keys->OnTestKeyUp(nullptr, shift, 0, &eaten)) && eaten;
    shift_ok &= SUCCEEDED(keys->OnKeyUp(nullptr, shift, 0, &eaten)) && eaten;
    keys->OnTestKeyDown(nullptr, shift, 0, &eaten);
    keys->OnTestKeyDown(nullptr, 'A', 0, &eaten);
    keys->OnTestKeyDown(nullptr, shift, 1L << 30, &eaten);
    keys->OnTestKeyUp(nullptr, shift, 0, &eaten);
    shift_ok &= !eaten;
    keys->OnKeyUp(nullptr, shift, 0, &eaten);
    shift_ok &= !eaten;
    keys->OnTestKeyDown(nullptr, shift, 0, &eaten);
    keys->OnSetFocus(FALSE);
    keys->OnTestKeyUp(nullptr, shift, 0, &eaten);
    shift_ok &= !eaten;
  }
  eaten = FALSE;
  keys->Release();
  if (FAILED(test_result) || !ordinary_key_passed || !shift_ok || can_unload() != S_FALSE) {
    processor->Release();
    factory->Release();
    FreeLibrary(module);
    return 7;
  }

  processor->Release();
  factory->Release();
  const bool unloaded = can_unload() == S_OK;
  FreeLibrary(module);
  if (!unloaded) return 8;
  std::puts("TSF COM smoke test passed");
  return 0;
}
