#include "globals.h"

namespace wubi_tsf {

HINSTANCE g_module = nullptr;
LONG g_dll_refs = 0;

const CLSID CLSID_WubiTextService =
    {0x65865558, 0x87cc, 0x41fd, {0xa1, 0xfb, 0x09, 0x3c, 0xc8, 0x65, 0x8d, 0x9c}};
const GUID GUID_WubiProfile =
    {0x4d15ac66, 0x7d15, 0x4abb, {0x8c, 0xb2, 0x43, 0x43, 0xf8, 0x5b, 0xdb, 0x4d}};
const GUID GUID_WubiDisplayAttrInput =
    {0xfaf804ef, 0x66cc, 0x4761, {0xb7, 0xc7, 0xd4, 0x4c, 0xb1, 0xe4, 0x16, 0x67}};

const GUID kTfcatTipKeyboard =
    {0x34745c63, 0xb2f0, 0x4784, {0x8b, 0x67, 0x5e, 0x12, 0xc8, 0x70, 0x1a, 0x31}};
const GUID kTfcatDisplayAttributeProvider =
    {0x046b8c80, 0x1647, 0x40f7, {0x9b, 0x21, 0xb9, 0x3b, 0x81, 0xaa, 0xbc, 0x1b}};
const GUID kTfcatTipcapImmersiveSupport =
    {0x13a016df, 0x560b, 0x46cd, {0x94, 0x7a, 0x4c, 0x3a, 0xf1, 0xe0, 0xe3, 0x5d}};
const GUID kTfcatTipcapSystraySupport =
    {0x25504fb4, 0x7bab, 0x4bc1, {0x9c, 0x69, 0xcf, 0x81, 0x89, 0x0f, 0x0e, 0xf5}};
// GUID_TFCAT_TIPCAP_UIELEMENTENABLED：支持 UIless（游戏、开始菜单搜索框自己画候选）
const GUID kTfcatTipcapUiElementEnabled = {0x49d2f9cf, 0x1f5e, 0x11d7, {0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c}};
const GUID kLbiInputMode =
    {0x2c77a81e, 0x41cc, 0x4178, {0xa3, 0xa7, 0x5f, 0x8a, 0x98, 0x75, 0x68, 0xe6}};
const GUID kCompartmentKeyboardOpenClose =
    {0x58273aad, 0x01bb, 0x4164, {0x95, 0xc6, 0x75, 0x5b, 0xa0, 0xb5, 0x16, 0x2d}};
const GUID kPropAttribute =
    {0x34b45670, 0x7526, 0x11d2, {0xa1, 0x47, 0x00, 0x10, 0x5a, 0x27, 0x99, 0xb5}};
const GUID kPropInputScope = {0x1713dd5a, 0x68e7, 0x4a5b, {0x9a, 0xf6, 0x59, 0x2a, 0x59, 0x5c, 0x77, 0x8d}};

std::wstring Utf8ToWide(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
  return w;
}

std::string WideToUtf8(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
  return s;
}

std::wstring ModuleDir() {
  wchar_t buf[MAX_PATH * 2] = {};
  DWORD n = GetModuleFileNameW(g_module, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
  std::wstring p(buf, n);
  size_t slash = p.find_last_of(L"\\/");
  return slash == std::wstring::npos ? std::wstring() : p.substr(0, slash);
}

std::wstring InstallRoot() {
  HKEY key = nullptr;
  // 32 位 DLL 也读 64 位视图，安装程序只写一份
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"Software\\WubiIME", 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &key) == ERROR_SUCCESS) {
    wchar_t buf[MAX_PATH * 2] = {};
    DWORD type = 0, size = sizeof(buf) - sizeof(wchar_t);
    LONG rc = RegQueryValueExW(key, L"InstallDir", nullptr, &type, reinterpret_cast<BYTE*>(buf), &size);
    RegCloseKey(key);
    if (rc == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
      std::wstring p(buf);
      while (!p.empty() && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
      if (!p.empty()) return p;
    }
  }
  return ModuleDir() + L"\\..";
}

}  // namespace wubi_tsf
