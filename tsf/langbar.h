// 托盘 / 输入指示器上的“输入模式”按钮（GUID_LBI_INPUTMODE）。
// 左键：中/英切换；右键：模式菜单（纯五笔 / 混输 / 纯拼音、中文标点、全角、候选排列）。
#pragma once

#include "globals.h"

namespace wubi_tsf {

class TextService;

// 生成圆角方块文字图标（UI 稿“托盘图标”）。调用者负责 DestroyIcon。
HICON CreateModeIcon(const wchar_t* text, COLORREF bg, int size);

class LangBarButton : public ITfLangBarItemButton, public ITfSource {
 public:
  explicit LangBarButton(TextService* owner);

  void Detach() { owner_ = nullptr; }
  void Refresh();  // 状态变化后通知系统刷新图标和文字
  void ShowMenu(POINT pt);

  // IUnknown
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override;
  STDMETHODIMP_(ULONG) Release() override;

  // ITfLangBarItem
  STDMETHODIMP GetInfo(TF_LANGBARITEMINFO* info) override;
  STDMETHODIMP GetStatus(DWORD* status) override;
  STDMETHODIMP Show(BOOL show) override;
  STDMETHODIMP GetTooltipString(BSTR* tip) override;

  // ITfLangBarItemButton
  STDMETHODIMP OnClick(TfLBIClick click, POINT pt, const RECT* area) override;
  STDMETHODIMP InitMenu(ITfMenu* menu) override;
  STDMETHODIMP OnMenuSelect(UINT id) override;
  STDMETHODIMP GetIcon(HICON* icon) override;
  STDMETHODIMP GetText(BSTR* text) override;

  // ITfSource
  STDMETHODIMP AdviseSink(REFIID riid, IUnknown* punk, DWORD* cookie) override;
  STDMETHODIMP UnadviseSink(DWORD cookie) override;

  // 菜单命令
  enum MenuId : UINT {
    kMenuWubi = 1, kMenuMixed, kMenuPinyin, kMenuPunct, kMenuFullShape, kMenuVertical,
    kMenuStatusBar, kMenuSettings, kMenuTraditional, kMenuCheckUpdate,
  };

 private:
  virtual ~LangBarButton();

  LONG refs_ = 1;
  TextService* owner_;
  ComPtr<ITfLangBarItemSink> sink_;
};

}  // namespace wubi_tsf
