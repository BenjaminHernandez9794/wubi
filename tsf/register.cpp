// 注册：COM 类（HKLM\Software\Classes\CLSID）+ TSF 输入法配置 + 类别。需要管理员权限（regsvr32）。
#include <string>

#include "globals.h"

namespace wubi_tsf {

namespace {

std::wstring GuidString(REFGUID g) {
  wchar_t buf[64] = {};
  StringFromGUID2(g, buf, 64);
  return buf;
}

std::wstring ModulePath() {
  wchar_t buf[MAX_PATH * 2] = {};
  DWORD n = GetModuleFileNameW(g_module, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
  return std::wstring(buf, n);
}

std::wstring ClsidKey() { return L"Software\\Classes\\CLSID\\" + GuidString(CLSID_WubiTextService); }

bool SetString(HKEY root, const std::wstring& sub, const wchar_t* name, const std::wstring& value) {
  HKEY key;
  if (RegCreateKeyExW(root, sub.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
    return false;
  LONG r = RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                          static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(key);
  return r == ERROR_SUCCESS;
}

const GUID* const kCategories[] = {
    &kTfcatTipKeyboard,
    &kTfcatDisplayAttributeProvider,
    &kTfcatTipcapImmersiveSupport,
    &kTfcatTipcapSystraySupport,
    &kTfcatTipcapUiElementEnabled,
};

}  // namespace

HRESULT RegisterServer() {
  // 1. COM 类
  const std::wstring key = ClsidKey();
  if (!SetString(HKEY_LOCAL_MACHINE, key, nullptr, kDisplayName) ||
      !SetString(HKEY_LOCAL_MACHINE, key + L"\\InprocServer32", nullptr, ModulePath()) ||
      !SetString(HKEY_LOCAL_MACHINE, key + L"\\InprocServer32", L"ThreadingModel", L"Apartment"))
    return SELFREG_E_CLASS;

  // 2. 输入法配置（简体中文）
  ITfInputProcessorProfileMgr* mgr = nullptr;
  HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                __uuidof(ITfInputProcessorProfileMgr), reinterpret_cast<void**>(&mgr));
  if (FAILED(hr)) return hr;
  const std::wstring icon = ModulePath();
  hr = mgr->RegisterProfile(CLSID_WubiTextService, kLangId, GUID_WubiProfile, kDisplayName,
                            static_cast<ULONG>(wcslen(kDisplayName)), icon.c_str(),
                            static_cast<ULONG>(icon.size()), 0 /*图标序号*/, nullptr, 0, TRUE, 0);
  mgr->Release();
  if (FAILED(hr)) return hr;

  // 3. 类别
  ITfCategoryMgr* cat = nullptr;
  hr = CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, __uuidof(ITfCategoryMgr),
                        reinterpret_cast<void**>(&cat));
  if (FAILED(hr)) return hr;
  for (const GUID* g : kCategories) {
    hr = cat->RegisterCategory(CLSID_WubiTextService, *g, CLSID_WubiTextService);
    if (FAILED(hr)) break;
  }
  cat->Release();
  return hr;
}

HRESULT UnregisterServer() {
  ITfCategoryMgr* cat = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                                 __uuidof(ITfCategoryMgr), reinterpret_cast<void**>(&cat)))) {
    for (const GUID* g : kCategories) cat->UnregisterCategory(CLSID_WubiTextService, *g, CLSID_WubiTextService);
    cat->Release();
  }
  ITfInputProcessorProfileMgr* mgr = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                 __uuidof(ITfInputProcessorProfileMgr), reinterpret_cast<void**>(&mgr)))) {
    mgr->UnregisterProfile(CLSID_WubiTextService, kLangId, GUID_WubiProfile, 0);
    mgr->Release();
  }
  RegDeleteTreeW(HKEY_LOCAL_MACHINE, ClsidKey().c_str());
  return S_OK;
}

}  // namespace wubi_tsf
