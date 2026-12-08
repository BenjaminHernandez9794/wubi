// DLL 入口、类工厂和 COM 导出函数。
#include "globals.h"
#include "text_service.h"

namespace wubi_tsf {
HRESULT RegisterServer();
HRESULT UnregisterServer();

namespace {

class ClassFactory : public IClassFactory {
 public:
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_INVALIDARG;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
      *ppv = static_cast<IClassFactory*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  // 静态对象：引用计数只影响 DLL 是否可卸载
  STDMETHODIMP_(ULONG) AddRef() override { DllAddRef(); return 2; }
  STDMETHODIMP_(ULONG) Release() override { DllRelease(); return 1; }

  STDMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
    if (!ppv) return E_INVALIDARG;
    *ppv = nullptr;
    if (outer) return CLASS_E_NOAGGREGATION;
    auto* ts = new (std::nothrow) TextService();
    if (!ts) return E_OUTOFMEMORY;
    HRESULT hr = ts->QueryInterface(riid, ppv);
    ts->Release();
    return hr;
  }
  STDMETHODIMP LockServer(BOOL lock) override {
    if (lock) DllAddRef();
    else DllRelease();
    return S_OK;
  }
};

ClassFactory g_factory;

}  // namespace
}  // namespace wubi_tsf

using namespace wubi_tsf;

extern "C" BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    g_module = instance;
    DisableThreadLibraryCalls(instance);
  }
  return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv) {
  if (!ppv) return E_INVALIDARG;
  *ppv = nullptr;
  if (!IsEqualCLSID(clsid, CLSID_WubiTextService)) return CLASS_E_CLASSNOTAVAILABLE;
  return g_factory.QueryInterface(riid, ppv);
}

STDAPI DllCanUnloadNow() { return g_dll_refs <= 0 ? S_OK : S_FALSE; }

STDAPI DllRegisterServer() {
  HRESULT hr = RegisterServer();
  if (FAILED(hr)) UnregisterServer();
  return hr;
}

STDAPI DllUnregisterServer() { return UnregisterServer(); }
