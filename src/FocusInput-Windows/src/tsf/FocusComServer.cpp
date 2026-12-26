#include <windows.h>
#include <unknwn.h>

#include <atomic>
#include <new>

#include "tsf/FocusComServer.h"
#include "tsf/FocusGuids.h"
#include "tsf/FocusTextInputProcessor.h"

namespace {
std::atomic<long> g_objects{0};
std::atomic<long> g_locks{0};

class FocusClassFactory final : public IClassFactory {
 public:
  FocusClassFactory() { focus::ModuleObjectCreated(); }
  ~FocusClassFactory() { focus::ModuleObjectDestroyed(); }

  STDMETHODIMP QueryInterface(REFIID riid, void** object) override {
    if (object == nullptr) return E_POINTER;
    *object = nullptr;
    if (riid != IID_IUnknown && riid != IID_IClassFactory) {
      return E_NOINTERFACE;
    }
    *object = static_cast<IClassFactory*>(this);
    AddRef();
    return S_OK;
  }

  STDMETHODIMP_(ULONG) AddRef() override {
    return static_cast<ULONG>(++references_);
  }

  STDMETHODIMP_(ULONG) Release() override {
    const ULONG count = static_cast<ULONG>(--references_);
    if (count == 0) delete this;
    return count;
  }

  STDMETHODIMP CreateInstance(IUnknown* outer, REFIID riid,
                              void** object) override {
    if (object == nullptr) return E_POINTER;
    *object = nullptr;
    if (outer != nullptr) return CLASS_E_NOAGGREGATION;
    auto* processor = new (std::nothrow) focus::FocusTextInputProcessor();
    if (processor == nullptr) return E_OUTOFMEMORY;
    const HRESULT result = processor->QueryInterface(riid, object);
    processor->Release();
    return result;
  }

  STDMETHODIMP LockServer(BOOL lock) override {
    if (lock) {
      ++g_locks;
    } else {
      --g_locks;
    }
    return S_OK;
  }

 private:
  std::atomic<long> references_{1};
};
}  // namespace

namespace focus {
void ModuleObjectCreated() { ++g_objects; }
void ModuleObjectDestroyed() { --g_objects; }
std::wstring ModulePath() {
  HMODULE module = ModuleInstance();
  if (module == nullptr) return {};
  wchar_t path[32768] = {};
  const DWORD length = GetModuleFileNameW(module, path, 32768);
  return length > 0 && length < 32768 ? std::wstring(path, length)
                                      : std::wstring();
}
HINSTANCE ModuleInstance() {
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&DllGetClassObject),
                          &module)) {
    return nullptr;
  }
  return module;
}
}  // namespace focus

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** object) {
  if (object == nullptr) return E_POINTER;
  *object = nullptr;
  if (clsid != focus::kClsidTip) return CLASS_E_CLASSNOTAVAILABLE;
  auto* factory = new (std::nothrow) FocusClassFactory();
  if (factory == nullptr) return E_OUTOFMEMORY;
  const HRESULT result = factory->QueryInterface(riid, object);
  factory->Release();
  return result;
}

STDAPI DllCanUnloadNow() {
  return g_objects.load() == 0 && g_locks.load() == 0 ? S_OK : S_FALSE;
}
