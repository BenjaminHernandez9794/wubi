#include "langbar.h"

#include <d2d1.h>
#include <dwrite.h>

#include "text_service.h"

namespace wubi_tsf {

namespace {

constexpr DWORD kSinkCookie = 0x5742;  // 只支持一个 sink

const wchar_t* ModeLabel(const TextService* ts) {
  if (!ts || ts->ascii_mode()) return L"英";
  switch (ts->settings().mode) {
    case wubi::InputMode::Wubi: return L"五";
    case wubi::InputMode::Pinyin: return L"拼";
    default: return L"混";
  }
}

COLORREF ModeColor(const TextService* ts) {
  if (!ts || ts->ascii_mode()) return RGB(0xB7, 0xC3, 0xCC);
  if (ts->settings().mode == wubi::InputMode::Pinyin) return RGB(0x4C, 0x9B, 0xE8);
  return RGB(0x2D, 0xB3, 0x9E);
}

std::wstring Tooltip(const TextService* ts) {
  if (!ts) return kDisplayName;
  if (ts->ascii_mode()) return L"英文（Shift 切换）";
  const Settings& s = ts->settings();
  std::wstring t = s.mode == wubi::InputMode::Wubi     ? L"纯五笔"
                   : s.mode == wubi::InputMode::Pinyin ? L"纯拼音"
                                                       : L"五笔拼音混输";
  t += s.full_shape ? L" · 全角" : L" · 半角";
  t += s.chinese_punct ? L" · 中文标点" : L" · 英文标点";
  if (s.traditional) t += L" · 繁体";
  return t;
}

}  // namespace

// ---------------------------------------------------------------- 图标

HICON CreateModeIcon(const wchar_t* text, COLORREF bg, int size) {
  BITMAPINFO bi = {};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = size;
  bi.bmiHeader.biHeight = -size;
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HDC screen = GetDC(nullptr);
  HBITMAP color = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  HDC mem = CreateCompatibleDC(screen);
  HGDIOBJ old = SelectObject(mem, color);

  ComPtr<ID2D1Factory> d2d;
  ComPtr<IDWriteFactory> dw;
  D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr,
                    reinterpret_cast<void**>(d2d.Put()));
  DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                      reinterpret_cast<IUnknown**>(dw.Put()));
  if (d2d && dw && color) {
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ComPtr<ID2D1DCRenderTarget> rt;
    ComPtr<IDWriteTextFormat> fmt;
    const float s = static_cast<float>(size);
    if (SUCCEEDED(d2d->CreateDCRenderTarget(&props, rt.Put())) &&
        SUCCEEDED(dw->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_BOLD,
                                       DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, s * 0.62f,
                                       L"zh-cn", fmt.Put()))) {
      RECT rc = {0, 0, size, size};
      rt->BindDC(mem, &rc);
      rt->BeginDraw();
      rt->Clear(D2D1::ColorF(0, 0, 0, 0));
      ComPtr<ID2D1SolidColorBrush> brush;
      rt->CreateSolidColorBrush(
          D2D1::ColorF(GetRValue(bg) / 255.f, GetGValue(bg) / 255.f, GetBValue(bg) / 255.f), brush.Put());
      rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(0, 0, s, s), s * 0.25f, s * 0.25f), brush.Get());
      brush->SetColor(D2D1::ColorF(1, 1, 1));
      fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
      fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
      rt->DrawText(text, static_cast<UINT32>(wcslen(text)), fmt.Get(), D2D1::RectF(0, 0, s, s), brush.Get());
      rt->EndDraw();
    }
    // 图标要求非预乘 alpha
    auto* px = static_cast<BYTE*>(bits);
    for (int i = 0; i < size * size; ++i, px += 4) {
      BYTE a = px[3];
      if (a && a != 255) {
        px[0] = static_cast<BYTE>(px[0] * 255 / a);
        px[1] = static_cast<BYTE>(px[1] * 255 / a);
        px[2] = static_cast<BYTE>(px[2] * 255 / a);
      }
    }
  }
  SelectObject(mem, old);
  DeleteDC(mem);
  ReleaseDC(nullptr, screen);

  HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
  ICONINFO ii = {};
  ii.fIcon = TRUE;
  ii.hbmColor = color;
  ii.hbmMask = mask;
  HICON icon = color ? CreateIconIndirect(&ii) : nullptr;
  if (color) DeleteObject(color);
  DeleteObject(mask);
  return icon;
}

// ---------------------------------------------------------------- LangBarButton

LangBarButton::LangBarButton(TextService* owner) : owner_(owner) { DllAddRef(); }
LangBarButton::~LangBarButton() { DllRelease(); }

STDMETHODIMP LangBarButton::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) return E_INVALIDARG;
  *ppv = nullptr;
  if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(ITfLangBarItem)) ||
      IsEqualIID(riid, __uuidof(ITfLangBarItemButton)))
    *ppv = static_cast<ITfLangBarItemButton*>(this);
  else if (IsEqualIID(riid, __uuidof(ITfSource)))
    *ppv = static_cast<ITfSource*>(this);
  if (!*ppv) return E_NOINTERFACE;
  AddRef();
  return S_OK;
}
STDMETHODIMP_(ULONG) LangBarButton::AddRef() { return InterlockedIncrement(&refs_); }
STDMETHODIMP_(ULONG) LangBarButton::Release() {
  LONG n = InterlockedDecrement(&refs_);
  if (n == 0) delete this;
  return n;
}

STDMETHODIMP LangBarButton::GetInfo(TF_LANGBARITEMINFO* info) {
  if (!info) return E_INVALIDARG;
  info->clsidService = CLSID_WubiTextService;
  info->guidItem = kLbiInputMode;
  info->dwStyle = TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_SHOWNINTRAY;
  info->ulSort = 0;
  lstrcpynW(info->szDescription, kDisplayName, TF_LBI_DESC_MAXLEN);
  return S_OK;
}
STDMETHODIMP LangBarButton::GetStatus(DWORD* status) {
  if (!status) return E_INVALIDARG;
  *status = 0;
  return S_OK;
}
STDMETHODIMP LangBarButton::Show(BOOL) { return E_NOTIMPL; }
STDMETHODIMP LangBarButton::GetTooltipString(BSTR* tip) {
  if (!tip) return E_INVALIDARG;
  *tip = SysAllocString(Tooltip(owner_).c_str());
  return *tip ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP LangBarButton::OnClick(TfLBIClick click, POINT pt, const RECT*) {
  if (!owner_) return S_OK;
  if (click == TF_LBI_CLK_LEFT) owner_->ToggleAscii();
  else ShowMenu(pt);
  return S_OK;
}

void LangBarButton::ShowMenu(POINT pt) {
  const Settings& s = owner_->settings();
  HMENU m = CreatePopupMenu();
  auto check = [](bool on) { return on ? MF_CHECKED : MF_UNCHECKED; };
  AppendMenuW(m, MF_STRING | check(s.mode == wubi::InputMode::Wubi), kMenuWubi, L"纯五笔\tCtrl+Shift+1");
  AppendMenuW(m, MF_STRING | check(s.mode == wubi::InputMode::Mixed), kMenuMixed, L"五笔拼音混输\tCtrl+Shift+2");
  AppendMenuW(m, MF_STRING | check(s.mode == wubi::InputMode::Pinyin), kMenuPinyin, L"纯拼音\tCtrl+Shift+3");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING | check(s.chinese_punct), kMenuPunct, L"中文标点\tCtrl+.");
  AppendMenuW(m, MF_STRING | check(s.full_shape), kMenuFullShape, L"全角\tShift+Space");
  AppendMenuW(m, MF_STRING | check(s.traditional), kMenuTraditional, L"简入繁出\tCtrl+Shift+F");
  AppendMenuW(m, MF_STRING | check(s.vertical), kMenuVertical, L"候选竖排");
  AppendMenuW(m, MF_STRING | check(s.show_status_bar), kMenuStatusBar, L"显示状态条");
  AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
  AppendMenuW(m, MF_STRING, kMenuSettings, L"设置和词库…");
  AppendMenuW(m, MF_STRING, kMenuCheckUpdate, L"检查更新…");
  HWND owner = owner_->menu_owner();
  UINT cmd = static_cast<UINT>(TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON |
                                                       TPM_BOTTOMALIGN, pt.x, pt.y, owner, nullptr));
  DestroyMenu(m);
  if (cmd && owner_) owner_->ApplyMenuCommand(cmd);
}

STDMETHODIMP LangBarButton::InitMenu(ITfMenu*) { return S_OK; }
STDMETHODIMP LangBarButton::OnMenuSelect(UINT id) {
  if (owner_) owner_->ApplyMenuCommand(id);
  return S_OK;
}

STDMETHODIMP LangBarButton::GetIcon(HICON* icon) {
  if (!icon) return E_INVALIDARG;
  *icon = CreateModeIcon(ModeLabel(owner_), ModeColor(owner_), GetSystemMetrics(SM_CXSMICON));
  return *icon ? S_OK : E_FAIL;
}

STDMETHODIMP LangBarButton::GetText(BSTR* text) {
  if (!text) return E_INVALIDARG;
  *text = SysAllocString(ModeLabel(owner_));
  return *text ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP LangBarButton::AdviseSink(REFIID riid, IUnknown* punk, DWORD* cookie) {
  if (!IsEqualIID(riid, __uuidof(ITfLangBarItemSink))) return CONNECT_E_CANNOTCONNECT;
  if (sink_) return CONNECT_E_ADVISELIMIT;
  if (!punk || !cookie) return E_INVALIDARG;
  ITfLangBarItemSink* s = nullptr;
  if (FAILED(punk->QueryInterface(__uuidof(ITfLangBarItemSink), reinterpret_cast<void**>(&s))))
    return E_NOINTERFACE;
  sink_.Attach(s);
  *cookie = kSinkCookie;
  return S_OK;
}

STDMETHODIMP LangBarButton::UnadviseSink(DWORD cookie) {
  if (cookie != kSinkCookie || !sink_) return CONNECT_E_NOCONNECTION;
  sink_.Reset();
  return S_OK;
}

void LangBarButton::Refresh() {
  if (sink_) sink_->OnUpdate(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP);
}

}  // namespace wubi_tsf
