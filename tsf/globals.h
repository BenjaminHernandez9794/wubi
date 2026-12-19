// TSF 前端公共定义：GUID、模块句柄、DLL 引用计数、字符串转换。
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>
#include <olectl.h>
#include "tsf_compat.h"

#include <string>

namespace wubi_tsf {

extern HINSTANCE g_module;
extern LONG g_dll_refs;

inline void DllAddRef() { InterlockedIncrement(&g_dll_refs); }
inline void DllRelease() { InterlockedDecrement(&g_dll_refs); }

// 本输入法自己的 GUID
extern const CLSID CLSID_WubiTextService;        // {65865558-87CC-41FD-A1FB-093CC8658D9C}
extern const GUID GUID_WubiProfile;              // {4D15AC66-7D15-4ABB-8CB2-4343F85BDB4D}
extern const GUID GUID_WubiDisplayAttrInput;     // {FAF804EF-66CC-4761-B7C7-D44CB1E41667}

// 系统定义的 GUID（自己声明一份，避免不同 SDK / mingw 的导出差异）
extern const GUID kTfcatTipKeyboard;
extern const GUID kTfcatDisplayAttributeProvider;
extern const GUID kTfcatTipcapImmersiveSupport;
extern const GUID kTfcatTipcapSystraySupport;
extern const GUID kTfcatTipcapUiElementEnabled;
extern const GUID kLbiInputMode;
extern const GUID kCompartmentKeyboardOpenClose;
extern const GUID kPropAttribute;
extern const GUID kPropInputScope;              // GUID_PROP_INPUTSCOPE

constexpr LANGID kLangId = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
constexpr wchar_t kDisplayName[] = L"五笔拼音混输";

std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);

// DLL 所在目录（末尾不带反斜杠）
std::wstring ModuleDir();
// 安装根目录（data\、wubi_settings.exe、wubi_update.exe 所在处）。
// v0.5.1 起 TSF DLL 装在 System32\IME\WubiIME（x86 在 SysWOW64\IME\WubiIME），不再和数据放一起，
// 由安装程序写 HKLM\Software\WubiIME\InstallDir 回指；读不到时退回 DLL 上一级目录（旧布局）。
std::wstring InstallRoot();

// 简单的 COM 智能指针，避免依赖 ATL / WRL（mingw 没有）
template <class T>
class ComPtr {
 public:
  ComPtr() = default;
  ComPtr(T* p) : p_(p) { if (p_) p_->AddRef(); }
  ComPtr(const ComPtr& o) : p_(o.p_) { if (p_) p_->AddRef(); }
  ~ComPtr() { Reset(); }
  ComPtr& operator=(const ComPtr& o) {
    if (this != &o) { Reset(); p_ = o.p_; if (p_) p_->AddRef(); }
    return *this;
  }
  void Reset() { if (p_) { p_->Release(); p_ = nullptr; } }
  T* Get() const { return p_; }
  T** Put() { Reset(); return &p_; }
  T* operator->() const { return p_; }
  explicit operator bool() const { return p_ != nullptr; }
  // 接管一个已经 AddRef 过的指针
  void Attach(T* p) { Reset(); p_ = p; }

 private:
  T* p_ = nullptr;
};

}  // namespace wubi_tsf
