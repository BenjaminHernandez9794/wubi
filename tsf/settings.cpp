#include "settings.h"

#include <shlobj.h>
#include <aclapi.h>
#include <sddl.h>

#include <algorithm>

namespace wubi_tsf {

namespace {
const wchar_t kKey[] = L"Software\\WubiIME";

DWORD ReadDword(HKEY key, const wchar_t* name, DWORD def) {
  DWORD v = 0, size = sizeof(v), type = 0;
  if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&v), &size) == ERROR_SUCCESS &&
      type == REG_DWORD)
    return v;
  return def;
}

void WriteDword(HKEY key, const wchar_t* name, DWORD v) {
  RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&v), sizeof(v));
}

std::wstring ReadString(HKEY key, const wchar_t* name, const std::wstring& def) {
  wchar_t buf[1024];
  DWORD size = sizeof(buf) - sizeof(wchar_t), type = 0;
  if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) == ERROR_SUCCESS &&
      type == REG_SZ) {
    buf[size / sizeof(wchar_t)] = 0;
    return buf;
  }
  return def;
}

void WriteString(HKEY key, const wchar_t* name, const std::wstring& v) {
  RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(v.c_str()),
                 static_cast<DWORD>((v.size() + 1) * sizeof(wchar_t)));
}

bool ReadBool(HKEY key, const wchar_t* name, bool def) { return ReadDword(key, name, def ? 1 : 0) != 0; }

std::string ToUtf8(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
  return s;
}
}  // namespace

void Settings::Load() {
  HKEY key;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return;
  DWORD m = ReadDword(key, L"Mode", static_cast<DWORD>(mode));
  if (m <= 2) mode = static_cast<wubi::InputMode>(m);
  chinese_punct = ReadBool(key, L"ChinesePunct", chinese_punct);
  full_shape = ReadBool(key, L"FullShape", full_shape);
  vertical = ReadBool(key, L"Vertical", vertical);
  page_size = std::clamp(static_cast<int>(ReadDword(key, L"PageSize", page_size)), 1, 9);
  font_size = std::clamp(static_cast<int>(ReadDword(key, L"FontSize", font_size)), 12, 40);
  theme = std::clamp(static_cast<int>(ReadDword(key, L"Theme", theme)), 0, 2);
  charset = std::clamp(static_cast<int>(ReadDword(key, L"Charset", charset)), 0, 2);
  auto_commit_unique = ReadBool(key, L"AutoCommitUnique", auto_commit_unique);
  fifth_code_commit = ReadBool(key, L"FifthCodeCommit", fifth_code_commit);
  empty_code_clear = ReadBool(key, L"EmptyCodeClear", empty_code_clear);
  prefix_hints = ReadBool(key, L"PrefixHints", prefix_hints);
  pinyin_wubi_hint = ReadBool(key, L"PinyinWubiHint", pinyin_wubi_hint);
  comma_period_paging = ReadBool(key, L"CommaPeriodPaging", comma_period_paging);
  learn_words = ReadBool(key, L"LearnWords", learn_words);
  adaptive_pinyin = ReadBool(key, L"AdaptivePinyin", adaptive_pinyin);
  adaptive_wubi = ReadBool(key, L"AdaptiveWubi", adaptive_wubi);
  show_status_bar = ReadBool(key, L"ShowStatusBar", show_status_bar);
  switch_hint = ReadBool(key, L"SwitchHint", switch_hint);
  scope_ascii = ReadBool(key, L"ScopeAscii", scope_ascii);
  scope_ascii_url = ReadBool(key, L"ScopeAsciiUrl", scope_ascii_url);
  temp_pinyin = ReadBool(key, L"TempPinyin", temp_pinyin);
  smart_punct = ReadBool(key, L"SmartPunct", smart_punct);
  shortcuts = ReadBool(key, L"Shortcuts", shortcuts);
  traditional = ReadBool(key, L"Traditional", traditional);
  auto_update = ReadBool(key, L"AutoUpdate", auto_update);
  auto_dict_update = ReadBool(key, L"AutoDictUpdate", auto_dict_update);
  update_mirror = ReadString(key, L"UpdateMirror", update_mirror);
  status_x = static_cast<int>(ReadDword(key, L"StatusX", static_cast<DWORD>(status_x)));
  status_y = static_cast<int>(ReadDword(key, L"StatusY", static_cast<DWORD>(status_y)));
  RegCloseKey(key);
}

void Settings::Save() const {
  HKEY key;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
      ERROR_SUCCESS)
    return;
  WriteDword(key, L"Mode", static_cast<DWORD>(mode));
  WriteDword(key, L"ChinesePunct", chinese_punct);
  WriteDword(key, L"FullShape", full_shape);
  WriteDword(key, L"Vertical", vertical);
  WriteDword(key, L"PageSize", page_size);
  WriteDword(key, L"FontSize", font_size);
  WriteDword(key, L"Theme", theme);
  WriteDword(key, L"Charset", charset);
  WriteDword(key, L"AutoCommitUnique", auto_commit_unique);
  WriteDword(key, L"FifthCodeCommit", fifth_code_commit);
  WriteDword(key, L"EmptyCodeClear", empty_code_clear);
  WriteDword(key, L"PrefixHints", prefix_hints);
  WriteDword(key, L"PinyinWubiHint", pinyin_wubi_hint);
  WriteDword(key, L"CommaPeriodPaging", comma_period_paging);
  WriteDword(key, L"LearnWords", learn_words);
  WriteDword(key, L"AdaptivePinyin", adaptive_pinyin);
  WriteDword(key, L"AdaptiveWubi", adaptive_wubi);
  WriteDword(key, L"ShowStatusBar", show_status_bar);
  WriteDword(key, L"SwitchHint", switch_hint);
  WriteDword(key, L"ScopeAscii", scope_ascii);
  WriteDword(key, L"ScopeAsciiUrl", scope_ascii_url);
  WriteDword(key, L"TempPinyin", temp_pinyin);
  WriteDword(key, L"SmartPunct", smart_punct);
  WriteDword(key, L"Shortcuts", shortcuts);
  WriteDword(key, L"Traditional", traditional);
  WriteDword(key, L"AutoUpdate", auto_update);
  WriteDword(key, L"AutoDictUpdate", auto_dict_update);
  WriteString(key, L"UpdateMirror", update_mirror);
  RegCloseKey(key);
}

void Settings::SaveStatusPos() const {
  HKEY key;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
      ERROR_SUCCESS)
    return;
  WriteDword(key, L"StatusX", static_cast<DWORD>(status_x));
  WriteDword(key, L"StatusY", static_cast<DWORD>(status_y));
  RegCloseKey(key);
}

void Settings::ApplyTo(wubi::Config* c) const {
  c->mode = mode;
  c->chinese_punct = chinese_punct;
  c->full_shape = full_shape;
  c->page_size = page_size;
  c->charset = static_cast<wubi::Charset>(charset);
  c->auto_commit_unique = auto_commit_unique;
  c->fifth_code_commit = fifth_code_commit;
  c->empty_code_clear = empty_code_clear;
  c->prefix_hints = prefix_hints;
  c->pinyin_wubi_hint = pinyin_wubi_hint;
  c->comma_period_paging = comma_period_paging;
  c->learn_words = learn_words;
  c->adaptive_pinyin = adaptive_pinyin;
  c->adaptive_wubi = adaptive_wubi;
  c->temp_pinyin = temp_pinyin;
  c->smart_punct = smart_punct;
  c->shortcuts = shortcuts;
  c->traditional = traditional;
}

std::wstring ReadSettingString(const wchar_t* name) {
  HKEY key;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return {};
  std::wstring v = ReadString(key, name, L"");
  RegCloseKey(key);
  return v;
}

void WriteSettingString(const wchar_t* name, const std::wstring& v) {
  HKEY key;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
    return;
  WriteString(key, name, v);
  RegCloseKey(key);
}

ULONGLONG ReadSettingQword(const wchar_t* name) {
  HKEY key;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return 0;
  ULONGLONG v = 0;
  DWORD size = sizeof(v), type = 0;
  if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&v), &size) != ERROR_SUCCESS ||
      type != REG_QWORD)
    v = 0;
  RegCloseKey(key);
  return v;
}

void WriteSettingQword(const wchar_t* name, ULONGLONG v) {
  HKEY key;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
    return;
  RegSetValueExW(key, name, 0, REG_QWORD, reinterpret_cast<const BYTE*>(&v), sizeof(v));
  RegCloseKey(key);
}

ULONGLONG SettingsStamp() {
  HKEY key;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return 0;
  FILETIME ft = {};
  RegQueryInfoKeyW(key, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
                   nullptr, &ft);
  RegCloseKey(key);
  return (static_cast<ULONGLONG>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

bool SystemUsesDarkTheme() {
  HKEY key;
  if (RegOpenKeyExW(HKEY_CURRENT_USER,
                    L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                    KEY_READ, &key) != ERROR_SUCCESS)
    return false;
  DWORD light = ReadDword(key, L"AppsUseLightTheme", 1);
  RegCloseKey(key);
  return light == 0;
}

std::wstring OnlineDictDir() {
  std::wstring d = ReadSettingString(L"DictDir");
  if (d.empty()) return {};
  for (const wchar_t* f : {L"\\wubi86.bin", L"\\pinyin.bin", L"\\s2t.bin"}) {
    DWORD a = GetFileAttributesW((d + f).c_str());
    if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) return {};
  }
  return d;
}

std::string UserDictPath() {
  wchar_t* p = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p)) && p) dir = p;
  if (p) CoTaskMemFree(p);
  if (dir.empty()) return {};
  return ToUtf8(dir + L"\\WubiIME\\user_dict.txt");
}

namespace {
// ALL APPLICATION PACKAGES（S-1-15-2-1）是否已有允许项
bool AclHasAppContainerAce(PACL acl, PSID sid) {
  if (!acl) return true;  // 空 DACL = 所有人可访问
  for (DWORD i = 0; i < acl->AceCount; ++i) {
    ACE_HEADER* h = nullptr;
    if (!GetAce(acl, i, reinterpret_cast<void**>(&h)) || h->AceType != ACCESS_ALLOWED_ACE_TYPE) continue;
    auto* ace = reinterpret_cast<ACCESS_ALLOWED_ACE*>(h);
    if (EqualSid(reinterpret_cast<PSID>(&ace->SidStart), sid)) return true;
  }
  return false;
}

void GrantAppContainerReadOn(const std::wstring& object, SE_OBJECT_TYPE type, DWORD rights) {
  PSID sid = nullptr;
  if (!ConvertStringSidToSidW(L"S-1-15-2-1", &sid)) return;
  PACL old_acl = nullptr, new_acl = nullptr;
  PSECURITY_DESCRIPTOR sd = nullptr;
  if (GetNamedSecurityInfoW(object.c_str(), type, DACL_SECURITY_INFORMATION, nullptr, nullptr, &old_acl, nullptr,
                            &sd) == ERROR_SUCCESS) {
    if (!AclHasAppContainerAce(old_acl, sid)) {
      EXPLICIT_ACCESSW ea = {};
      ea.grfAccessPermissions = rights;
      ea.grfAccessMode = GRANT_ACCESS;
      ea.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
      ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
      ea.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
      ea.Trustee.ptstrName = static_cast<LPWSTR>(sid);
      if (SetEntriesInAclW(1, &ea, old_acl, &new_acl) == ERROR_SUCCESS) {
        SetNamedSecurityInfoW(const_cast<LPWSTR>(object.c_str()), type, DACL_SECURITY_INFORMATION, nullptr, nullptr,
                              new_acl, nullptr);
        LocalFree(new_acl);
      }
    }
    LocalFree(sd);
  }
  LocalFree(sid);
}
}  // namespace

void GrantAppContainerReadAccess() {
  // 设置键：开始菜单、搜索框、商店应用里的输入法要读 DictDir 和各项设置
  HKEY key = nullptr;
  if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_READ, nullptr, &key, nullptr) == ERROR_SUCCESS)
    RegCloseKey(key);
  GrantAppContainerReadOn(std::wstring(L"CURRENT_USER\\") + kKey, SE_REGISTRY_KEY, KEY_READ);
  // 用户词库目录（%APPDATA%\WubiIME）：只读，沙盒里造词照旧不写
  wchar_t* p = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p)) && p) dir = p;
  if (p) CoTaskMemFree(p);
  if (!dir.empty()) {
    dir += L"\\WubiIME";
    CreateDirectoryW(dir.c_str(), nullptr);
    GrantAppContainerReadOn(dir, SE_FILE_OBJECT, GENERIC_READ | GENERIC_EXECUTE);
  }
}

}  // namespace wubi_tsf
