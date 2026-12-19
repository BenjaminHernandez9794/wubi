#include "text_service.h"

#include "search_provider.h"

#include <inputscope.h>
#include <shellapi.h>

#include <cstdarg>
#include <cstdio>

#include "display_attribute.h"
#include "edit_session.h"
#include "langbar.h"

namespace wubi_tsf {

namespace {

bool KeyDown(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

// 调试日志：HKCU\Software\WubiIME\DebugLog=1 时写到 %TEMP%\wubi_ime.log
void DebugLog(const char* fmt, ...) {
  static int enabled = -1;
  if (enabled < 0) {
    DWORD v = 0, size = sizeof(v);
    enabled = RegGetValueW(HKEY_CURRENT_USER, L"Software\\WubiIME", L"DebugLog", RRF_RT_REG_DWORD, nullptr, &v,
                           &size) == ERROR_SUCCESS && v != 0;
  }
  if (!enabled) return;
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  wchar_t path[MAX_PATH];
  GetTempPathW(MAX_PATH, path);
  wcscat_s(path, L"wubi_ime.log");
  HANDLE f = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return;
  char line[600];
  int n = snprintf(line, sizeof(line), "[%lu] %s\r\n", GetCurrentProcessId(), buf);
  DWORD w = 0;
  WriteFile(f, line, n, &w, nullptr);
  CloseHandle(f);
}

bool FileExists(const std::wstring& path) {
  DWORD a = GetFileAttributesW(path.c_str());
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

}  // namespace

TextService::TextService() { DllAddRef(); }

TextService::~TextService() { DllRelease(); }

// ---------------------------------------------------------------- IUnknown

STDMETHODIMP TextService::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) return E_INVALIDARG;
  *ppv = nullptr;
  if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(ITfTextInputProcessor)) ||
      IsEqualIID(riid, __uuidof(ITfTextInputProcessorEx)))
    *ppv = static_cast<ITfTextInputProcessorEx*>(this);
  else if (IsEqualIID(riid, __uuidof(ITfThreadMgrEventSink)))
    *ppv = static_cast<ITfThreadMgrEventSink*>(this);
  else if (IsEqualIID(riid, __uuidof(ITfKeyEventSink)))
    *ppv = static_cast<ITfKeyEventSink*>(this);
  else if (IsEqualIID(riid, __uuidof(ITfCompositionSink)))
    *ppv = static_cast<ITfCompositionSink*>(this);
  else if (IsEqualIID(riid, __uuidof(ITfDisplayAttributeProvider)))
    *ppv = static_cast<ITfDisplayAttributeProvider*>(this);
  else if (IsEqualIID(riid, __uuidof(ITfCompartmentEventSink)))
    *ppv = static_cast<ITfCompartmentEventSink*>(this);
  else if (IsEqualIID(riid, __uuidof(ITfFunctionProvider)))
    *ppv = static_cast<ITfFunctionProvider*>(this);
  if (!*ppv) return E_NOINTERFACE;
  AddRef();
  return S_OK;
}

STDMETHODIMP_(ULONG) TextService::AddRef() { return InterlockedIncrement(&refs_); }

STDMETHODIMP_(ULONG) TextService::Release() {
  LONG n = InterlockedDecrement(&refs_);
  if (n == 0) delete this;
  return n;
}

// ---------------------------------------------------------------- 激活 / 停用

STDMETHODIMP TextService::Activate(ITfThreadMgr* thread_mgr, TfClientId client_id) {
  return ActivateEx(thread_mgr, client_id, 0);
}

STDMETHODIMP TextService::ActivateEx(ITfThreadMgr* thread_mgr, TfClientId client_id, DWORD) {
  thread_mgr_ = thread_mgr;
  client_id_ = client_id;

  settings_.Load();
  settings_stamp_ = SettingsStamp();
  settings_.ApplyTo(&engine_.config());
  engine_loaded_ = LoadEngine();
  if (engine_loaded_) engine_.OpenUserDict(UserDictPath());

  if (!InitThreadMgrSink() || !InitKeySink()) {
    Deactivate();
    return E_FAIL;
  }

  // 注册组字串显示属性
  ComPtr<ITfCategoryMgr> cat;
  if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                                 __uuidof(ITfCategoryMgr), reinterpret_cast<void**>(cat.Put()))))
    cat->RegisterGUID(GUID_WubiDisplayAttrInput, &input_attr_atom_);

  candidates_.Create([this](int action) { OnCandidateClick(action); });

  // 语言栏 / 托盘按钮
  ComPtr<ITfLangBarItemMgr> lbim;
  if (SUCCEEDED(thread_mgr_->QueryInterface(__uuidof(ITfLangBarItemMgr),
                                            reinterpret_cast<void**>(lbim.Put())))) {
    langbar_ = new LangBarButton(this);
    lbim->AddItem(langbar_);
  }

  status_.Create([this](int action, POINT pt) { OnStatusAction(action, pt); });
  ui_ = new CandidateListUI(this);

  // 搜索框集成：注册功能提供者，开始菜单 / 搜索会来要 ITfFnSearchCandidateProvider
  ComPtr<ITfSourceSingle> single;
  if (SUCCEEDED(thread_mgr_->QueryInterface(__uuidof(ITfSourceSingle), reinterpret_cast<void**>(single.Put()))) &&
      single &&
      SUCCEEDED(single->AdviseSingleSink(client_id_, __uuidof(ITfFunctionProvider),
                                         static_cast<ITfFunctionProvider*>(this))))
    function_provider_advised_ = true;

  SetOpenClose(true);
  InitCompartmentSink();
  focused_ = true;
  UpdateStatus();
  return S_OK;
}

STDMETHODIMP TextService::Deactivate() {
  if (composition_ && composition_context_) {
    ComPtr<ITfContext> ctx = composition_context_;
    EditSession::Run(ctx.Get(), client_id_, TF_ES_SYNC | TF_ES_READWRITE, [&](TfEditCookie ec) {
      EndComposition(ec, ctx.Get());
      return S_OK;
    });
  }
  composition_.Reset();
  composition_context_.Reset();
  engine_.Reset();
  engine_.user_dict().Flush();
  candidates_.Destroy();
  if (ui_) {
    ui_->Detach();
    ui_->Release();
    ui_ = nullptr;
  }
  status_.Destroy();
  hint_.Destroy();

  UninitCompartmentSink();
  if (langbar_ && thread_mgr_) {
    ComPtr<ITfLangBarItemMgr> lbim;
    if (SUCCEEDED(thread_mgr_->QueryInterface(__uuidof(ITfLangBarItemMgr),
                                              reinterpret_cast<void**>(lbim.Put()))))
      lbim->RemoveItem(langbar_);
  }
  if (langbar_) {
    langbar_->Detach();
    langbar_->Release();
    langbar_ = nullptr;
  }
  if (function_provider_advised_ && thread_mgr_) {
    ComPtr<ITfSourceSingle> single;
    if (SUCCEEDED(thread_mgr_->QueryInterface(__uuidof(ITfSourceSingle), reinterpret_cast<void**>(single.Put()))) &&
        single)
      single->UnadviseSingleSink(client_id_, __uuidof(ITfFunctionProvider));
    function_provider_advised_ = false;
  }
  UninitKeySink();
  UninitThreadMgrSink();
  thread_mgr_.Reset();
  client_id_ = TF_CLIENTID_NULL;
  return S_OK;
}

bool TextService::LoadEngine() {
  // 优先用在线更新的词库（%LOCALAPPDATA%\WubiIME\dicts\<版本>，由 wubi_update.exe 下载并写 HKCU DictDir）
  // 安装布局（v0.5.1 起）：DLL 在 System32\IME\WubiIME，词库在 <安装目录>\data\*.bin（由 InstallRoot() 回指）
  // 旧布局 / 免安装包：<目录>\x64\wubi_tsf.dll + <目录>\data
  const std::wstring dir = ModuleDir();
  const std::wstring root = InstallRoot();
  const std::wstring candidates[] = {OnlineDictDir(), root + L"\\data", dir + L"\\data", dir + L"\\..\\data", dir};
  for (const auto& d : candidates) {
    if (d.empty()) continue;
    if (FileExists(d + L"\\wubi86.bin") && FileExists(d + L"\\pinyin.bin")) {
      std::string err;
      if (engine_.Load(WideToUtf8(d), &err)) {
        dict_dir_ = d;
        DebugLog("dict dir: %ls", d.c_str());
        return true;
      }
      DebugLog("dict load failed (%ls): %s", d.c_str(), err.c_str());
    }
  }
  return false;
}

// 更新程序换了在线词库（DictDir 变了）：不在组字时换上新词库，加载失败继续用原来的
void TextService::ReloadDictsIfChanged() {
  if (!engine_loaded_ || engine_.composing()) return;
  std::wstring d = OnlineDictDir();
  if (d.empty() || _wcsicmp(d.c_str(), dict_dir_.c_str()) == 0) return;
  std::string err;
  if (engine_.Load(WideToUtf8(d), &err)) {
    dict_dir_ = d;
    DebugLog("dict reloaded: %ls", d.c_str());
  } else {
    DebugLog("dict reload failed (%ls): %s", d.c_str(), err.c_str());
  }
  dict_check_pending_ = false;
}

bool TextService::InitThreadMgrSink() {
  ComPtr<ITfSource> src;
  if (FAILED(thread_mgr_->QueryInterface(__uuidof(ITfSource), reinterpret_cast<void**>(src.Put()))))
    return false;
  return SUCCEEDED(src->AdviseSink(__uuidof(ITfThreadMgrEventSink),
                                   static_cast<ITfThreadMgrEventSink*>(this), &thread_mgr_cookie_));
}

void TextService::UninitThreadMgrSink() {
  if (thread_mgr_cookie_ == TF_INVALID_COOKIE || !thread_mgr_) return;
  ComPtr<ITfSource> src;
  if (SUCCEEDED(thread_mgr_->QueryInterface(__uuidof(ITfSource), reinterpret_cast<void**>(src.Put()))))
    src->UnadviseSink(thread_mgr_cookie_);
  thread_mgr_cookie_ = TF_INVALID_COOKIE;
}

bool TextService::InitKeySink() {
  ComPtr<ITfKeystrokeMgr> km;
  if (FAILED(thread_mgr_->QueryInterface(__uuidof(ITfKeystrokeMgr), reinterpret_cast<void**>(km.Put()))))
    return false;
  return SUCCEEDED(km->AdviseKeyEventSink(client_id_, static_cast<ITfKeyEventSink*>(this), TRUE));
}

void TextService::UninitKeySink() {
  if (!thread_mgr_) return;
  ComPtr<ITfKeystrokeMgr> km;
  if (SUCCEEDED(thread_mgr_->QueryInterface(__uuidof(ITfKeystrokeMgr), reinterpret_cast<void**>(km.Put()))))
    km->UnadviseKeyEventSink(client_id_);
}

// ---------------------------------------------------------------- 中英开关（系统输入指示器共用）

static ComPtr<ITfCompartment> OpenCloseCompartment(ITfThreadMgr* tm) {
  ComPtr<ITfCompartmentMgr> mgr;
  ComPtr<ITfCompartment> c;
  if (tm && SUCCEEDED(tm->QueryInterface(__uuidof(ITfCompartmentMgr), reinterpret_cast<void**>(mgr.Put()))))
    mgr->GetCompartment(kCompartmentKeyboardOpenClose, c.Put());
  return c;
}

bool TextService::InitCompartmentSink() {
  ComPtr<ITfCompartment> c = OpenCloseCompartment(thread_mgr_.Get());
  ComPtr<ITfSource> src;
  if (!c || FAILED(c->QueryInterface(__uuidof(ITfSource), reinterpret_cast<void**>(src.Put()))))
    return false;
  return SUCCEEDED(src->AdviseSink(__uuidof(ITfCompartmentEventSink),
                                   static_cast<ITfCompartmentEventSink*>(this), &compartment_cookie_));
}

void TextService::UninitCompartmentSink() {
  if (compartment_cookie_ == TF_INVALID_COOKIE) return;
  ComPtr<ITfCompartment> c = OpenCloseCompartment(thread_mgr_.Get());
  ComPtr<ITfSource> src;
  if (c && SUCCEEDED(c->QueryInterface(__uuidof(ITfSource), reinterpret_cast<void**>(src.Put()))))
    src->UnadviseSink(compartment_cookie_);
  compartment_cookie_ = TF_INVALID_COOKIE;
}

void TextService::SetOpenClose(bool open) {
  ComPtr<ITfCompartment> c = OpenCloseCompartment(thread_mgr_.Get());
  if (!c) return;
  VARIANT v;
  VariantInit(&v);
  v.vt = VT_I4;
  v.lVal = open ? 1 : 0;
  updating_openclose_ = true;
  c->SetValue(client_id_, &v);
  updating_openclose_ = false;
}

bool TextService::GetOpenClose() {
  ComPtr<ITfCompartment> c = OpenCloseCompartment(thread_mgr_.Get());
  if (!c) return true;
  VARIANT v;
  VariantInit(&v);
  if (FAILED(c->GetValue(&v)) || v.vt != VT_I4) return true;
  return v.lVal != 0;
}

STDMETHODIMP TextService::OnChange(REFGUID guid) {
  if (!IsEqualGUID(guid, kCompartmentKeyboardOpenClose) || updating_openclose_) return S_OK;
  // 系统（例如输入指示器、Ctrl+Space）切换了中英
  const bool ascii = !GetOpenClose();
  if (ascii != engine_.ascii_mode()) {
    if (engine_.composing() && composition_context_) CommitRawAndReset(composition_context_.Get());
    engine_.set_ascii_mode(ascii);
    HideCandidates();
    if (langbar_) langbar_->Refresh();
    UpdateStatus();
  }
  return S_OK;
}

void TextService::CheckInputScope(ITfDocumentMgr* focus) {
  if (!settings_.scope_ascii || !focus) return;
  ComPtr<ITfContext> ctx;
  if (FAILED(focus->GetTop(ctx.Put())) || !ctx) return;
  ComPtr<TextService> self(this);
  const bool include_url = settings_.scope_ascii_url;
  HRESULT hr_run = EditSession::Run(ctx.Get(), client_id_, TF_ES_ASYNCDONTCARE | TF_ES_READ,
                   [this, self, ctx, include_url](TfEditCookie ec) {
    if (!thread_mgr_) return S_OK;
    // 输入范围是应用提供的属性：先用 GetAppProperty（Chromium 等），再退回 GetProperty
    ComPtr<ITfReadOnlyProperty> prop;
    ComPtr<ITfRange> range;
    HRESULT hr_p = ctx->GetAppProperty(kPropInputScope, prop.Put());
    if (FAILED(hr_p) || !prop) {
      ComPtr<ITfProperty> p2;
      hr_p = ctx->GetProperty(kPropInputScope, p2.Put());
      if (SUCCEEDED(hr_p) && p2) prop = ComPtr<ITfReadOnlyProperty>(p2.Get());
    }
    if (FAILED(hr_p) || !prop) {
      DebugLog("scope: GetProperty hr=%08lx", static_cast<unsigned long>(hr_p));
      return S_OK;
    }
    // 优先用当前选区（光标处），取不到再用文档开头
    TF_SELECTION sel = {};
    ULONG nsel = 0;
    if (SUCCEEDED(ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &nsel)) && nsel == 1 && sel.range)
      range.Attach(sel.range);
    else if (FAILED(ctx->GetStart(ec, range.Put())) || !range)
      return S_OK;
    VARIANT v;
    VariantInit(&v);
    bool ascii = false;
    HRESULT hr_v = prop->GetValue(ec, range.Get(), &v);
    DebugLog("scope: GetValue hr=%08lx vt=%d", static_cast<unsigned long>(hr_v), v.vt);
    if (SUCCEEDED(hr_v) && v.vt == VT_UNKNOWN && v.punkVal) {
      ITfInputScope* is = nullptr;
      if (SUCCEEDED(v.punkVal->QueryInterface(__uuidof(ITfInputScope), reinterpret_cast<void**>(&is))) && is) {
        InputScope* scopes = nullptr;
        UINT n = 0;
        if (SUCCEEDED(is->GetInputScopes(&scopes, &n)) && scopes) {
          for (UINT i = 0; i < n; ++i) {
            int s = static_cast<int>(scopes[i]);
            DebugLog("scope: [%u]=%d", i, s);
            if (s == IS_PASSWORD || s == IS_EMAIL_USERNAME || s == IS_EMAIL_SMTPEMAILADDRESS ||
                s == IS_LOGINNAME || s == IS_DIGITS || s == IS_NUMBER || s == IS_ALPHANUMERIC_HALFWIDTH ||
                s == IS_FILE_FULLFILEPATH || s == IS_FILE_FILENAME || (s >= 32 && s <= 35) ||
                (include_url && s == IS_URL))
              ascii = true;
          }
          CoTaskMemFree(scopes);
        }
        is->Release();
      }
    }
    VariantClear(&v);
    if (ascii && !engine_.ascii_mode()) {
      // 临时切英文，不改用户自己的选择；换到普通输入框会恢复
      engine_.set_ascii_mode(true);
      SetOpenClose(false);
      HideCandidates();
      if (langbar_) langbar_->Refresh();
      UpdateStatus();
    }
    return S_OK;
  });
  DebugLog("scope: run hr=%08lx", static_cast<unsigned long>(hr_run));
}

void TextService::RestoreUserAscii() {
  if (engine_.ascii_mode() != user_ascii_) {
    engine_.set_ascii_mode(user_ascii_);
    if (langbar_) langbar_->Refresh();
    UpdateStatus();
  }
  if (GetOpenClose() == user_ascii_) SetOpenClose(!user_ascii_);
}

void TextService::ToggleAscii() {
  if (engine_.composing() && composition_context_) CommitRawAndReset(composition_context_.Get());
  engine_.set_ascii_mode(!engine_.ascii_mode());
  user_ascii_ = engine_.ascii_mode();
  HideCandidates();
  SetOpenClose(!engine_.ascii_mode());
  if (langbar_) langbar_->Refresh();
  UpdateStatus();
  ShowSwitchHint(engine_.ascii_mode() ? L"英" : L"中");
}

void TextService::SettingsChanged() {
  settings_.ApplyTo(&engine_.config());
  settings_.Save();
  settings_stamp_ = SettingsStamp();
  if (langbar_) langbar_->Refresh();
  UpdateStatus();
}

void TextService::CheckSettings() {
  ULONGLONG s = SettingsStamp();
  if (s == settings_stamp_) {
    if (dict_check_pending_ && !engine_.composing()) ReloadDictsIfChanged();
    return;
  }
  settings_stamp_ = s;
  dict_check_pending_ = true;
  ReloadDictsIfChanged();
  settings_.Load();
  settings_.ApplyTo(&engine_.config());
  if (langbar_) langbar_->Refresh();
  UpdateStatus();
}

HWND TextService::FocusWindow() {
  HWND w = nullptr;
  ComPtr<ITfDocumentMgr> dm;
  ComPtr<ITfContext> ctx;
  ComPtr<ITfContextView> view;
  if (thread_mgr_ && SUCCEEDED(thread_mgr_->GetFocus(dm.Put())) && dm && SUCCEEDED(dm->GetTop(ctx.Put())) &&
      ctx && SUCCEEDED(ctx->GetActiveView(view.Put())) && view)
    view->GetWnd(&w);
  if (!w) w = GetFocus();
  return w ? GetAncestor(w, GA_ROOT) : nullptr;
}

void TextService::UpdateStatus() {
  if (!settings_.show_status_bar || !focused_ || !foreground_ || !thread_mgr_) {
    status_.Hide();
    return;
  }
  StatusInfo info;
  info.ascii = engine_.ascii_mode();
  info.full_shape = settings_.full_shape;
  info.chinese_punct = settings_.chinese_punct;
  info.mode = settings_.mode;
  info.dark = settings_.theme == 2 || (settings_.theme == 0 && SystemUsesDarkTheme());
  if (status_.visible()) status_.Update(info);
  else status_.Show(info, settings_.status_x, settings_.status_y, FocusWindow());
}

void TextService::ShowSwitchHint(const std::wstring& text) {
  if (!settings_.switch_hint || !thread_mgr_) return;
  const bool dark = settings_.theme == 2 || (settings_.theme == 0 && SystemUsesDarkTheme());
  ComPtr<ITfDocumentMgr> dm;
  ComPtr<ITfContext> ctx;
  RECT rc = {};
  bool ok = false;
  if (SUCCEEDED(thread_mgr_->GetFocus(dm.Put())) && dm && SUCCEEDED(dm->GetTop(ctx.Put())) && ctx) {
    EditSession::Run(ctx.Get(), client_id_, TF_ES_SYNC | TF_ES_READ, [&](TfEditCookie ec) {
      TF_SELECTION sel = {};
      ULONG n = 0;
      ComPtr<ITfContextView> view;
      if (SUCCEEDED(ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &n)) && n == 1 && sel.range) {
        BOOL clipped = FALSE;
        if (SUCCEEDED(ctx->GetActiveView(view.Put())) && view &&
            SUCCEEDED(view->GetTextExt(ec, sel.range, &rc, &clipped)) && rc.bottom > rc.top)
          ok = true;
        sel.range->Release();
      }
      return S_OK;
    });
  }
  if (!ok) {
    GUITHREADINFO gti = {};
    gti.cbSize = sizeof(gti);
    if (GetGUIThreadInfo(GetCurrentThreadId(), &gti) && gti.hwndCaret) {
      rc = gti.rcCaret;
      MapWindowPoints(gti.hwndCaret, nullptr, reinterpret_cast<POINT*>(&rc), 2);
      ok = rc.bottom > rc.top;
    }
  }
  if (!ok) return;  // 拿不到光标位置就不提示（状态条和托盘图标仍会变）
  hint_.Show(text, rc, FocusWindow(), dark);
}

void TextService::OnStatusAction(int action, POINT pt) {
  switch (action) {
    case StatusBar::kToggleAscii: ToggleAscii(); break;
    case StatusBar::kToggleShape: ApplyMenuCommand(LangBarButton::kMenuFullShape); break;
    case StatusBar::kTogglePunct: ApplyMenuCommand(LangBarButton::kMenuPunct); break;
    case StatusBar::kNextMode: {
      int m = (static_cast<int>(settings_.mode) + 1) % 3;
      ApplyMenuCommand(m == 0 ? LangBarButton::kMenuWubi : m == 1 ? LangBarButton::kMenuMixed
                                                                  : LangBarButton::kMenuPinyin);
      break;
    }
    case StatusBar::kMenu: ShowLangMenu(pt); break;
    case StatusBar::kMoved:
      settings_.status_x = pt.x;
      settings_.status_y = pt.y;
      settings_.SaveStatusPos();
      settings_stamp_ = SettingsStamp();
      break;
  }
}

void TextService::ShowLangMenu(POINT pt) {
  if (langbar_) langbar_->ShowMenu(pt);
}

void TextService::ApplyMenuCommand(UINT id) {
  switch (id) {
    case LangBarButton::kMenuWubi: settings_.mode = wubi::InputMode::Wubi; break;
    case LangBarButton::kMenuMixed: settings_.mode = wubi::InputMode::Mixed; break;
    case LangBarButton::kMenuPinyin: settings_.mode = wubi::InputMode::Pinyin; break;
    case LangBarButton::kMenuPunct: settings_.chinese_punct = !settings_.chinese_punct; break;
    case LangBarButton::kMenuFullShape: settings_.full_shape = !settings_.full_shape; break;
    case LangBarButton::kMenuVertical: settings_.vertical = !settings_.vertical; break;
    case LangBarButton::kMenuStatusBar: settings_.show_status_bar = !settings_.show_status_bar; break;
    case LangBarButton::kMenuTraditional: settings_.traditional = !settings_.traditional; break;
    case LangBarButton::kMenuCheckUpdate: {
      std::wstring dir = ModuleDir();
      std::wstring exe = InstallRoot() + L"\\wubi_update.exe";
      if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) exe = dir + L"\\..\\wubi_update.exe";
      if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) exe = dir + L"\\wubi_update.exe";
      ShellExecuteW(nullptr, L"open", exe.c_str(), L"--check", nullptr, SW_SHOWNORMAL);
      return;
    }
    case LangBarButton::kMenuSettings: {
      std::wstring dir = ModuleDir();
      std::wstring exe = InstallRoot() + L"\\wubi_settings.exe";
      if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) exe = dir + L"\\..\\wubi_settings.exe";
      if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) exe = dir + L"\\wubi_settings.exe";
      ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
      return;
    }
    default: return;
  }
  SettingsChanged();
  switch (id) {
    case LangBarButton::kMenuWubi: ShowSwitchHint(L"纯五笔"); break;
    case LangBarButton::kMenuMixed: ShowSwitchHint(L"五笔拼音混输"); break;
    case LangBarButton::kMenuPinyin: ShowSwitchHint(L"纯拼音"); break;
    case LangBarButton::kMenuPunct: ShowSwitchHint(settings_.chinese_punct ? L"中文标点" : L"英文标点"); break;
    case LangBarButton::kMenuFullShape: ShowSwitchHint(settings_.full_shape ? L"全角" : L"半角"); break;
    case LangBarButton::kMenuTraditional: ShowSwitchHint(settings_.traditional ? L"繁體" : L"简体"); break;
    default: break;
  }
}

HWND TextService::menu_owner() const {
  HWND fg = GetForegroundWindow();
  return fg ? fg : GetDesktopWindow();
}

// ---------------------------------------------------------------- 焦点

STDMETHODIMP TextService::OnSetFocus(ITfDocumentMgr* focus, ITfDocumentMgr*) {
  // 切换到别的文档：丢掉未完成的组字（应用会自己结束旧文档里的组字）
  if (!composition_) engine_.Reset();
  HideCandidates();
  doc_hwnd_ = nullptr;
  focused_ = focus != nullptr;
  DebugLog("OnSetFocus doc=%p", static_cast<void*>(focus));
  CheckSettings();
  engine_.ResetPunctState();
  UpdateStatus();
  // 有的应用（如 Edge 地址栏）会把系统中英开关关掉，换到别的输入框后恢复用户自己的选择
  if (focus) {
    RestoreUserAscii();
    CheckInputScope(focus);
  }
  return S_OK;
}

STDMETHODIMP TextService::OnSetFocus(BOOL foreground) {
  foreground_ = foreground != FALSE;
  if (!foreground) {
    HideCandidates();
    hint_.Hide();
    engine_.user_dict().Flush();
  }
  UpdateStatus();
  return S_OK;
}

// ---------------------------------------------------------------- 按键

TextService::KeyPlan TextService::PlanKey(WPARAM wp, LPARAM lp) const {
  KeyPlan p;
  const UINT vk = static_cast<UINT>(wp);
  const bool ctrl = KeyDown(VK_CONTROL), alt = KeyDown(VK_MENU), shift = KeyDown(VK_SHIFT);

  if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN ||
      vk == VK_CAPITAL)
    return p;

  // 快捷键：Ctrl+Shift+1/2/3 切模式，Ctrl+. 切中英文标点，Shift+Space 切全/半角，Ctrl+Shift+F 简入繁出
  if (ctrl && shift && !alt && vk >= '1' && vk <= '3') {
    p.action = KeyAction::SetMode;
    p.mode = static_cast<wubi::InputMode>(vk - '1');
    return p;
  }
  if (ctrl && !shift && !alt && vk == VK_OEM_PERIOD && !engine_.ascii_mode()) {
    p.action = KeyAction::TogglePunct;
    return p;
  }
  if (ctrl && shift && !alt && vk == 'F' && !engine_.ascii_mode()) {
    p.action = KeyAction::ToggleTraditional;
    return p;
  }
  if (shift && !ctrl && !alt && vk == VK_SPACE && !engine_.composing()) {
    p.action = KeyAction::ToggleShape;
    return p;
  }

  // 英文状态只在全角时处理字符（转成全角），其余按键全部交给应用
  if (!engine_loaded_ || (engine_.ascii_mode() && !settings_.full_shape)) return p;

  wubi::KeyEvent k;
  k.ctrl = ctrl;
  k.alt = alt;
  bool mapped = true;
  const bool vertical = settings_.vertical;
  switch (vk) {
    case VK_SPACE: k.code = wubi::KeyEvent::Space; break;
    case VK_RETURN: k.code = wubi::KeyEvent::Enter; break;
    case VK_BACK: k.code = wubi::KeyEvent::Backspace; break;
    case VK_ESCAPE: k.code = wubi::KeyEvent::Escape; break;
    case VK_PRIOR: k.code = wubi::KeyEvent::PageUp; break;
    case VK_NEXT: k.code = wubi::KeyEvent::PageDown; break;
    case VK_LEFT: k.code = vertical ? wubi::KeyEvent::PageUp : wubi::KeyEvent::Up; break;
    case VK_RIGHT: k.code = vertical ? wubi::KeyEvent::PageDown : wubi::KeyEvent::Down; break;
    case VK_UP: k.code = vertical ? wubi::KeyEvent::Up : wubi::KeyEvent::PageUp; break;
    case VK_DOWN: k.code = vertical ? wubi::KeyEvent::Down : wubi::KeyEvent::PageDown; break;
    default: {
      BYTE state[256];
      if (!GetKeyboardState(state)) { mapped = false; break; }
      state[VK_CONTROL] = state[VK_LCONTROL] = state[VK_RCONTROL] = 0;  // 只要字符本身
      state[VK_MENU] = state[VK_LMENU] = state[VK_RMENU] = 0;
      wchar_t buf[4] = {};
      const UINT scan = (static_cast<UINT>(lp) >> 16) & 0xFF;
      int n = ToUnicode(vk, scan, state, buf, 4, 0x4 /*不改变内核键盘状态*/);
      if (n == 1 && buf[0] >= 0x20 && buf[0] < 0x7F) {
        k.code = wubi::KeyEvent::Char;
        k.ch = static_cast<char>(buf[0]);
      } else {
        mapped = false;
      }
    }
  }

  if (mapped && engine_.WouldHandle(k)) {
    p.action = KeyAction::Engine;
    p.key = k;
  } else if (engine_.composing() && !ctrl && !alt) {
    p.action = KeyAction::Swallow;  // 组字中的其他键（Tab、Home 等）先吞掉，避免光标跑走
  }
  return p;
}

// 说明：TSF 一般先调 OnTestKeyDown，只有返回 eaten 时才调 OnKeyDown；
// 但有的应用会直接调 OnKeyDown，所以两边都要维护 Shift 状态。
STDMETHODIMP TextService::OnTestKeyDown(ITfContext*, WPARAM wp, LPARAM lp, BOOL* eaten) {
  if (wp == VK_SHIFT) {
    if (!(lp & 0x40000000)) shift_pending_ = true;  // 忽略自动重复
    *eaten = FALSE;
    return S_OK;
  }
  shift_pending_ = false;
  if (!engine_.composing()) CheckSettings();
  *eaten = PlanKey(wp, lp).action != KeyAction::None;
  if (!*eaten && engine_loaded_ && wp != VK_CONTROL && wp != VK_MENU && wp != VK_LWIN && wp != VK_RWIN &&
      wp != VK_CAPITAL) {
    // 交给应用的键：记下字符，供智能标点判断（例如 3.14 里的点）
    BYTE state[256];
    wchar_t buf[4] = {};
    char ch = 0;
    if (!KeyDown(VK_CONTROL) && !KeyDown(VK_MENU) && GetKeyboardState(state) &&
        ToUnicode(static_cast<UINT>(wp), (static_cast<UINT>(lp) >> 16) & 0xFF, state, buf, 4, 0x4) == 1 &&
        buf[0] >= 0x20 && buf[0] < 0x7F)
      ch = static_cast<char>(buf[0]);
    engine_.NotePassthrough(ch);
  }
  return S_OK;
}

STDMETHODIMP TextService::OnKeyDown(ITfContext* ctx, WPARAM wp, LPARAM lp, BOOL* eaten) {
  if (wp == VK_SHIFT) {
    if (!(lp & 0x40000000)) shift_pending_ = true;
    *eaten = FALSE;
    return S_OK;
  }
  shift_pending_ = false;
  if (!engine_.composing()) engine_.user_dict().ReloadIfChanged();
  KeyPlan p = PlanKey(wp, lp);
  *eaten = p.action != KeyAction::None;
  switch (p.action) {
    case KeyAction::None:
    case KeyAction::Swallow:
      break;
    case KeyAction::SetMode:
      if (engine_.composing()) CommitRawAndReset(ctx);
      ApplyMenuCommand(p.mode == wubi::InputMode::Wubi ? LangBarButton::kMenuWubi
                       : p.mode == wubi::InputMode::Pinyin ? LangBarButton::kMenuPinyin
                                                           : LangBarButton::kMenuMixed);
      break;
    case KeyAction::TogglePunct:
      ApplyMenuCommand(LangBarButton::kMenuPunct);
      break;
    case KeyAction::ToggleShape:
      ApplyMenuCommand(LangBarButton::kMenuFullShape);
      break;
    case KeyAction::ToggleTraditional:
      if (engine_.composing()) CommitRawAndReset(ctx);
      ApplyMenuCommand(LangBarButton::kMenuTraditional);
      break;
    case KeyAction::Engine: {
      wubi::KeyResult r = engine_.ProcessKey(p.key);
      ApplyResult(ctx, r);
      break;
    }
  }
  return S_OK;
}

STDMETHODIMP TextService::OnTestKeyUp(ITfContext*, WPARAM wp, LPARAM, BOOL* eaten) {
  *eaten = FALSE;
  if (wp != VK_SHIFT) return S_OK;
  if (KeyDown(VK_CONTROL) || KeyDown(VK_MENU)) shift_pending_ = false;
  *eaten = shift_pending_ ? TRUE : FALSE;  // 吃掉才会收到 OnKeyUp
  return S_OK;
}

STDMETHODIMP TextService::OnKeyUp(ITfContext*, WPARAM wp, LPARAM, BOOL* eaten) {
  *eaten = FALSE;
  if (wp == VK_SHIFT && shift_pending_) {
    shift_pending_ = false;
    *eaten = TRUE;
    ToggleAscii();  // 单按 Shift：中英切换，组字中的编码原样上屏
  }
  return S_OK;
}

void TextService::CommitRawAndReset(ITfContext* ctx) {
  wubi::KeyResult r;
  r.handled = true;
  r.commit = engine_.TakeRawInput();
  ApplyResult(ctx, r);
}

void TextService::OnCandidateClick(int action) {
  ITfContext* ctx = composition_context_.Get();
  if (!ctx || !engine_.composing()) return;
  wubi::KeyResult r;
  if (action == CandidateWindow::kPrevPage) r = engine_.ProcessKey(wubi::KeyEvent::Special(wubi::KeyEvent::PageUp));
  else if (action == CandidateWindow::kNextPage) r = engine_.ProcessKey(wubi::KeyEvent::Special(wubi::KeyEvent::PageDown));
  else if (action >= 0 && action < 9) r = engine_.SelectOnPage(action);
  else return;
  ApplyResult(ctx, r);
}

// ---------------------------------------------------------------- 候选显示 + UI 元素

void TextService::ShowCandidates(const RECT& caret) {
  last_caret_ = caret;
  UpdateUiElement();
  if (!ui_ || ui_->shown()) candidates_.Show(engine_.context(), settings_, caret);
  else candidates_.Hide();  // UIless 程序自己画候选
}

void TextService::HideCandidates() {
  candidates_.Hide();
  EndUiElement();
}

void TextService::UpdateUiElement() {
  if (!ui_ || !thread_mgr_) return;
  std::vector<std::wstring> items;
  for (const auto& c : engine_.context().page) items.push_back(Utf8ToWide(c.text));
  ComPtr<ITfDocumentMgr> dm;
  thread_mgr_->GetFocus(dm.Put());
  ui_->SetContent(std::move(items), static_cast<UINT>(engine_.context().highlighted), dm.Get());
  ComPtr<ITfUIElementMgr> mgr;
  if (FAILED(thread_mgr_->QueryInterface(__uuidof(ITfUIElementMgr), reinterpret_cast<void**>(mgr.Put()))) || !mgr)
    return;
  if (!ui_began_) {
    BOOL show = TRUE;
    DWORD id = 0;
    if (SUCCEEDED(mgr->BeginUIElement(ui_, &show, &id))) {
      ui_began_ = true;
      ui_id_ = id;
      ui_->set_shown(show != FALSE);
    }
  } else {
    mgr->UpdateUIElement(ui_id_);
  }
}

void TextService::EndUiElement() {
  if (!ui_began_ || !thread_mgr_) return;
  ui_began_ = false;
  ComPtr<ITfUIElementMgr> mgr;
  if (SUCCEEDED(thread_mgr_->QueryInterface(__uuidof(ITfUIElementMgr), reinterpret_cast<void**>(mgr.Put()))) && mgr)
    mgr->EndUIElement(ui_id_);
}

void TextService::OnUiElementShow(bool show) {
  if (show && engine_.composing()) candidates_.Show(engine_.context(), settings_, last_caret_);
  else candidates_.Hide();
}

void TextService::OnUiElementSelect(int index) {
  ITfContext* ctx = composition_context_.Get();
  if (!ctx || !engine_.composing()) return;
  ApplyResult(ctx, engine_.SelectOnPage(index));
}

void TextService::OnUiElementAbort() {
  ITfContext* ctx = composition_context_.Get();
  engine_.Reset();
  if (ctx) ApplyResult(ctx, wubi::KeyResult());
  else HideCandidates();
}

// ---------------------------------------------------------------- 写入文档

void TextService::ApplyResult(ITfContext* ctx, const wubi::KeyResult& r) {
  if (!ctx) return;
  const std::wstring commit = Utf8ToWide(r.commit);
  RECT caret = {};
  bool have_caret = false;
  ComPtr<ITfContext> hold(ctx);
  // 按键回调里可以同步编辑；鼠标点击等场景退回异步
  HRESULT hr = EditSession::Run(ctx, client_id_, TF_ES_SYNC | TF_ES_READWRITE, [&](TfEditCookie ec) {
    UpdateDocument(ec, ctx, commit, &caret, &have_caret);
    return S_OK;
  });
  if (hr == TF_E_SYNCHRONOUS || FAILED(hr)) {
    ComPtr<TextService> self(this);  // 异步会话执行前保持文本服务存活
    EditSession::Run(ctx, client_id_, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE,
                     [this, self, hold, commit](TfEditCookie ec) {
                       if (!thread_mgr_) return S_OK;  // 已停用
                       RECT rc = {};
                       bool ok = false;
                       UpdateDocument(ec, hold.Get(), commit, &rc, &ok);
                       if (engine_.composing() && ok) ShowCandidates(rc);
                       else if (!engine_.composing()) HideCandidates();
                       return S_OK;
                     });
    return;
  }

  if (engine_.composing()) {
    if (!have_caret) {
      POINT pt;
      GetCaretPos(&pt);
      ClientToScreen(GetFocus(), &pt);
      caret = {pt.x, pt.y, pt.x + 1, pt.y + 20};
    }
    ShowCandidates(caret);
  } else {
    HideCandidates();
  }
}

void TextService::UpdateDocument(TfEditCookie ec, ITfContext* ctx, const std::wstring& commit, RECT* caret,
                                 bool* have_caret) {
  if (!commit.empty()) {
    if (composition_ || StartComposition(ec, ctx)) {
      SetCompositionText(ec, ctx, commit, false);
      EndComposition(ec, ctx);
    }
  }
  if (engine_.composing()) {
    if (!composition_) StartComposition(ec, ctx);
    if (composition_) {
      SetCompositionText(ec, ctx, Utf8ToWide(engine_.context().preedit), true);
      *have_caret = CaretRect(ec, ctx, caret);
      UpdateDocWindow(ec, ctx);
    }
  } else if (composition_) {
    SetCompositionText(ec, ctx, L"", false);
    EndComposition(ec, ctx);
  }
}

bool TextService::StartComposition(TfEditCookie ec, ITfContext* ctx) {
  ComPtr<ITfInsertAtSelection> ins;
  ComPtr<ITfContextComposition> cc;
  ComPtr<ITfRange> range;
  if (FAILED(ctx->QueryInterface(__uuidof(ITfInsertAtSelection), reinterpret_cast<void**>(ins.Put()))) ||
      FAILED(ctx->QueryInterface(__uuidof(ITfContextComposition), reinterpret_cast<void**>(cc.Put()))))
    return false;
  if (FAILED(ins->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, range.Put())) || !range)
    return false;
  ComPtr<ITfComposition> comp;
  if (FAILED(cc->StartComposition(ec, range.Get(), static_cast<ITfCompositionSink*>(this), comp.Put())) ||
      !comp)
    return false;
  composition_ = comp;
  composition_context_ = ctx;
  // 选区放到组字区域上
  TF_SELECTION sel = {};
  sel.range = range.Get();
  sel.style.ase = TF_AE_NONE;
  sel.style.fInterimChar = FALSE;
  ctx->SetSelection(ec, 1, &sel);
  return true;
}

void TextService::SetCompositionText(TfEditCookie ec, ITfContext* ctx, const std::wstring& text, bool attr) {
  ComPtr<ITfRange> range;
  if (!composition_ || FAILED(composition_->GetRange(range.Put())) || !range) return;
  range->SetText(ec, 0, text.c_str(), static_cast<LONG>(text.size()));

  ComPtr<ITfProperty> prop;
  if (SUCCEEDED(ctx->GetProperty(kPropAttribute, prop.Put())) && prop) {
    if (attr && input_attr_atom_ != TF_INVALID_GUIDATOM && !text.empty()) {
      VARIANT v;
      VariantInit(&v);
      v.vt = VT_I4;
      v.lVal = static_cast<LONG>(input_attr_atom_);
      prop->SetValue(ec, range.Get(), &v);
    } else {
      prop->Clear(ec, range.Get());
    }
  }

  // 光标放在组字串末尾
  ComPtr<ITfRange> end;
  if (SUCCEEDED(range->Clone(end.Put()))) {
    end->Collapse(ec, TF_ANCHOR_END);
    TF_SELECTION sel = {};
    sel.range = end.Get();
    sel.style.ase = TF_AE_NONE;
    sel.style.fInterimChar = FALSE;
    ctx->SetSelection(ec, 1, &sel);
  }
}

void TextService::EndComposition(TfEditCookie ec, ITfContext* ctx) {
  if (!composition_) return;
  ComPtr<ITfRange> range;
  ComPtr<ITfProperty> prop;
  if (SUCCEEDED(composition_->GetRange(range.Put())) && range &&
      SUCCEEDED(ctx->GetProperty(kPropAttribute, prop.Put())) && prop)
    prop->Clear(ec, range.Get());
  composition_->EndComposition(ec);
  composition_.Reset();
  composition_context_.Reset();
}

void TextService::UpdateDocWindow(TfEditCookie, ITfContext* ctx) {
  ComPtr<ITfContextView> view;
  HWND w = nullptr;
  if (SUCCEEDED(ctx->GetActiveView(view.Put())) && view) view->GetWnd(&w);
  if (!w) w = GetFocus();
  if (w) w = GetAncestor(w, GA_ROOT);
  doc_hwnd_ = w;
  // 候选窗作为文档窗口的从属窗口：在开始菜单搜索、UWP 等沉浸式窗口里也能浮在上面
  candidates_.SetOwner(w);
}

bool TextService::CaretRect(TfEditCookie ec, ITfContext* ctx, RECT* rc) {
  ComPtr<ITfRange> range;
  ComPtr<ITfContextView> view;
  if (!composition_ || FAILED(composition_->GetRange(range.Put())) || !range ||
      FAILED(ctx->GetActiveView(view.Put())) || !view)
    return false;
  // 用组字串开头定位候选窗（跟 UI 稿一致：候选窗左边对齐组字串）
  ComPtr<ITfRange> start;
  if (FAILED(range->Clone(start.Put()))) return false;
  start->Collapse(ec, TF_ANCHOR_START);
  BOOL clipped = FALSE;
  RECT r = {};
  if (FAILED(view->GetTextExt(ec, start.Get(), &r, &clipped))) return false;
  if (r.left == 0 && r.top == 0 && r.right == 0 && r.bottom == 0) {
    if (FAILED(view->GetTextExt(ec, range.Get(), &r, &clipped))) return false;
  }
  if (r.bottom <= r.top) return false;
  *rc = r;
  return true;
}

STDMETHODIMP TextService::OnCompositionTerminated(TfEditCookie, ITfComposition*) {
  // 应用强制结束了组字（例如鼠标点到别处）
  composition_.Reset();
  composition_context_.Reset();
  engine_.Reset();
  HideCandidates();
  return S_OK;
}

// ---------------------------------------------------------------- 显示属性

STDMETHODIMP TextService::EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** out) {
  if (!out) return E_INVALIDARG;
  *out = new wubi_tsf::EnumDisplayAttributeInfo();
  return S_OK;
}

STDMETHODIMP TextService::GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo** out) {
  if (!out) return E_INVALIDARG;
  *out = nullptr;
  if (!IsEqualGUID(guid, GUID_WubiDisplayAttrInput)) return E_INVALIDARG;
  *out = new DisplayAttributeInfo();
  return S_OK;
}

}  // namespace wubi_tsf

namespace wubi_tsf {

// ---------------------------------------------------------------- 搜索框集成

STDMETHODIMP TextService::GetType(GUID* guid) {
  if (!guid) return E_INVALIDARG;
  *guid = CLSID_WubiTextService;
  return S_OK;
}

STDMETHODIMP TextService::GetDescription(BSTR* desc) {
  if (!desc) return E_INVALIDARG;
  *desc = SysAllocString(L"五笔拼音混输");
  return *desc ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP TextService::GetFunction(REFGUID guid, REFIID riid, IUnknown** out) {
  if (!out) return E_INVALIDARG;
  *out = nullptr;
  DebugLog("GetFunction requested");
  if (!IsEqualGUID(guid, GUID_NULL)) return E_NOINTERFACE;
  if (IsEqualIID(riid, __uuidof(ITfFnSearchCandidateProvider)) || IsEqualIID(riid, __uuidof(ITfFunction))) {
    auto* p = new SearchCandidateProvider(this);
    HRESULT hr = p->QueryInterface(riid, reinterpret_cast<void**>(out));
    p->Release();
    return hr;
  }
  return QueryInterface(riid, reinterpret_cast<void**>(out));
}

std::vector<std::wstring> TextService::SearchCandidates(const std::wstring& query) {
  std::vector<std::wstring> raw;
  if (!engine_loaded_) return raw;
  const auto& ctx = engine_.context();
  std::string code;
  std::wstring prefix;  // 组字中已选好、还没上屏的字
  if (engine_.composing() && !ctx.input.empty()) {
    code = ctx.input;
    const std::string& pre = ctx.preedit;
    if (pre.size() >= ctx.input.size() && pre.compare(pre.size() - ctx.input.size(), ctx.input.size(), ctx.input) == 0)
      prefix = Utf8ToWide(pre.substr(0, pre.size() - ctx.input.size()));
  } else {
    for (wchar_t c : query) {
      if ((c >= L'a' && c <= L'z') || c == L'\'') code.push_back(static_cast<char>(c));
      else if (c >= L'A' && c <= L'Z') code.push_back(static_cast<char>(c - L'A' + L'a'));
    }
  }
  if (code.empty()) return raw;
  // 只要转换结果，不要逐码提示这类联想；优先完整消耗编码的候选
  std::vector<std::wstring> full, partial;
  for (const auto& c : engine_.Query(code)) {
    if (c.source == wubi::CandidateSource::WubiHint || c.source == wubi::CandidateSource::Completion) continue;
    std::wstring text = prefix + Utf8ToWide(engine_.Output(c.text));
    (c.consumed >= code.size() ? full : partial).push_back(std::move(text));
  }
  raw = full.empty() ? std::move(partial) : std::move(full);
  std::vector<std::wstring> out = FilterSearchCandidates(raw, 10);
  DebugLog("search candidates for '%s': %u", code.c_str(), static_cast<unsigned>(out.size()));
  return out;
}

bool TextService::WantsKeyInComposition(WPARAM wp, LPARAM lp) const {
  return engine_.composing() && PlanKey(wp, lp).action != KeyAction::None;
}

void TextService::CommitRawFromUiElement() {
  if (composition_context_ && engine_.composing()) CommitRawAndReset(composition_context_.Get());
}

}  // namespace wubi_tsf
