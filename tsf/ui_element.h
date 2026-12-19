// 候选列表 UI 元素：向系统报告候选内容。全屏游戏等“UIless”程序会关掉我们的候选窗，
// 改为通过这个接口读取候选自己画；普通程序里它只是个旁观者，候选仍由 CandidateWindow 显示。
#pragma once

#include <ctffunc.h>

#include <string>
#include <vector>

#include "globals.h"

namespace wubi_tsf {

class TextService;

class CandidateListUI : public ITfCandidateListUIElementBehavior, public ITfIntegratableCandidateListUIElement {
 public:
  explicit CandidateListUI(TextService* owner) : owner_(owner) {}
  void Detach() { owner_ = nullptr; }

  void SetContent(std::vector<std::wstring> items, UINT selection, ITfDocumentMgr* dm);
  bool shown() const { return shown_; }
  void set_shown(bool s) { shown_ = s; }

  // IUnknown
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
  STDMETHODIMP_(ULONG) Release() override {
    LONG n = InterlockedDecrement(&refs_);
    if (n == 0) delete this;
    return n;
  }

  // ITfUIElement
  STDMETHODIMP GetDescription(BSTR* desc) override;
  STDMETHODIMP GetGUID(GUID* guid) override;
  STDMETHODIMP Show(BOOL show) override;
  STDMETHODIMP IsShown(BOOL* show) override;

  // ITfCandidateListUIElement
  STDMETHODIMP GetUpdatedFlags(DWORD* flags) override;
  STDMETHODIMP GetDocumentMgr(ITfDocumentMgr** dm) override;
  STDMETHODIMP GetCount(UINT* count) override;
  STDMETHODIMP GetSelection(UINT* index) override;
  STDMETHODIMP GetString(UINT index, BSTR* str) override;
  STDMETHODIMP GetPageIndex(UINT* index, UINT size, UINT* page_count) override;
  STDMETHODIMP SetPageIndex(UINT* index, UINT page_count) override;
  STDMETHODIMP GetCurrentPage(UINT* page) override;

  // ITfCandidateListUIElementBehavior
  STDMETHODIMP SetSelection(UINT index) override;
  STDMETHODIMP Finalize() override;
  STDMETHODIMP Abort() override;

  // ITfIntegratableCandidateListUIElement（开始菜单 / Windows 搜索把候选内联画在搜索框下）
  STDMETHODIMP SetIntegrationStyle(GUID style) override;
  STDMETHODIMP GetSelectionStyle(TfIntegratableCandidateListSelectionStyle* style) override;
  STDMETHODIMP OnKeyDown(WPARAM wp, LPARAM lp, BOOL* eaten) override;
  STDMETHODIMP ShowCandidateNumbers(BOOL* show) override;
  STDMETHODIMP FinalizeExactCompositionString() override;

 private:
  virtual ~CandidateListUI() = default;
  LONG refs_ = 1;
  TextService* owner_;
  std::vector<std::wstring> items_;
  UINT selection_ = 0;
  DWORD flags_ = 0;
  bool shown_ = true;
  ComPtr<ITfDocumentMgr> dm_;
};

}  // namespace wubi_tsf
