#include "settings.h"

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
}  // namespace

void Settings::Load() {
  HKEY key;
  if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return;
  DWORD m = ReadDword(key, L"Mode", static_cast<DWORD>(mode));
  if (m <= 2) mode = static_cast<wubi::InputMode>(m);
  chinese_punct = ReadDword(key, L"ChinesePunct", chinese_punct) != 0;
  full_shape = ReadDword(key, L"FullShape", full_shape) != 0;
  vertical = ReadDword(key, L"Vertical", vertical) != 0;
  page_size = std::clamp(static_cast<int>(ReadDword(key, L"PageSize", page_size)), 1, 9);
  font_size = std::clamp(static_cast<int>(ReadDword(key, L"FontSize", font_size)), 12, 40);
  theme = std::clamp(static_cast<int>(ReadDword(key, L"Theme", theme)), 0, 2);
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
  RegCloseKey(key);
}

void Settings::ApplyTo(wubi::Config* c) const {
  c->mode = mode;
  c->chinese_punct = chinese_punct;
  c->full_shape = full_shape;
  c->page_size = page_size;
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

}  // namespace wubi_tsf
