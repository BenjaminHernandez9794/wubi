#include "ui_element.h"

#include "text_service.h"

namespace wubi_tsf {

namespace {
// {9B4B3A41-2C7E-4C8F-9E5A-3F1D6B2C8A17}：本输入法候选列表 UI 元素
const GUID kCandidateUiGuid = {0x9b4b3a41, 0x2c7e, 0x4c8f, {0x9e, 0x5a, 0x3f, 0x1d, 0x6b, 0x2c, 0x8a, 0x17}};
// GUID_INTEGRATIONSTYLE_SEARCHBOX {E6D1BD11-82F7-4903-AE21-1A6397CDE2EB}（ctffunc.h 里只有声明）
const GUID kIntegrationStyleSearchBox = {0xe6d1bd11, 0x82f7, 0x4903, {0xae, 0x21, 0x1a, 0x63, 0x97, 0xcd, 0xe2, 0xeb}};
}

void CandidateListUI::SetContent(std::vector<std::wstring> items, UINT selection, ITfDocumentMgr* dm) {
  flags_ = 0;
  if (items != items_) flags_ |= TF_CLUIE_COUNT | TF_CLUIE_STRING;
  if (selection != selection_) flags_ |= TF_CLUIE_SELECTION;
  if (dm != dm_.Get()) flags_ |= TF_CLUIE_DOCUMENTMGR;
  items_ = std::move(items);
  selection_ = selection;
  dm_ = ComPtr<ITfDocumentMgr>(dm);
}

STDMETHODIMP CandidateListUI::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) return E_INVALIDARG;
  *ppv = nullptr;
  if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(ITfUIElement)) ||
      IsEqualIID(riid, __uuidof(ITfCandidateListUIElement)) ||
      IsEqualIID(riid, __uuidof(ITfCandidateListUIElementBehavior)))
    *ppv = static_cast<ITfCandidateListUIElementBehavior*>(this);
  else if (IsEqualIID(riid, __uuidof(ITfIntegratableCandidateListUIElement)))
    *ppv = static_cast<ITfIntegratableCandidateListUIElement*>(this);
  if (!*ppv) return E_NOINTERFACE;
  AddRef();
  return S_OK;
}

STDMETHODIMP CandidateListUI::GetDescription(BSTR* desc) {
  if (!desc) return E_INVALIDARG;
  *desc = SysAllocString(L"五笔拼音混输 候选");
  return *desc ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CandidateListUI::GetGUID(GUID* guid) {
  if (!guid) return E_INVALIDARG;
  *guid = kCandidateUiGuid;
  return S_OK;
}

STDMETHODIMP CandidateListUI::Show(BOOL show) {
  shown_ = show != FALSE;
  if (owner_) owner_->OnUiElementShow(shown_);
  return S_OK;
}

STDMETHODIMP CandidateListUI::IsShown(BOOL* show) {
  if (!show) return E_INVALIDARG;
  *show = shown_ ? TRUE : FALSE;
  return S_OK;
}

STDMETHODIMP CandidateListUI::GetUpdatedFlags(DWORD* flags) {
  if (!flags) return E_INVALIDARG;
  *flags = flags_;
  return S_OK;
}

STDMETHODIMP CandidateListUI::GetDocumentMgr(ITfDocumentMgr** dm) {
  if (!dm) return E_INVALIDARG;
  *dm = dm_.Get();
  if (*dm) (*dm)->AddRef();
  return *dm ? S_OK : E_FAIL;
}

STDMETHODIMP CandidateListUI::GetCount(UINT* count) {
  if (!count) return E_INVALIDARG;
  *count = static_cast<UINT>(items_.size());
  return S_OK;
}

STDMETHODIMP CandidateListUI::GetSelection(UINT* index) {
  if (!index) return E_INVALIDARG;
  *index = selection_;
  return S_OK;
}

STDMETHODIMP CandidateListUI::GetString(UINT index, BSTR* str) {
  if (!str) return E_INVALIDARG;
  *str = nullptr;
  if (index >= items_.size()) return E_INVALIDARG;
  *str = SysAllocString(items_[index].c_str());
  return *str ? S_OK : E_OUTOFMEMORY;
}

// 只报告当前页：一页，起点 0
STDMETHODIMP CandidateListUI::GetPageIndex(UINT* index, UINT size, UINT* page_count) {
  if (!page_count) return E_INVALIDARG;
  *page_count = 1;
  if (index && size >= 1) index[0] = 0;
  return S_OK;
}

STDMETHODIMP CandidateListUI::SetPageIndex(UINT*, UINT) { return S_OK; }

STDMETHODIMP CandidateListUI::GetCurrentPage(UINT* page) {
  if (!page) return E_INVALIDARG;
  *page = 0;
  return S_OK;
}

STDMETHODIMP CandidateListUI::SetSelection(UINT index) {
  if (index >= items_.size()) return E_INVALIDARG;
  selection_ = index;
  return S_OK;
}

STDMETHODIMP CandidateListUI::Finalize() {
  if (owner_) owner_->OnUiElementSelect(static_cast<int>(selection_));
  return S_OK;
}

STDMETHODIMP CandidateListUI::Abort() {
  if (owner_) owner_->OnUiElementAbort();
  return S_OK;
}

// ---------------------------------------------------------------- 搜索框集成

STDMETHODIMP CandidateListUI::SetIntegrationStyle(GUID style) {
  return IsEqualGUID(style, kIntegrationStyleSearchBox) ? S_OK : E_NOTIMPL;
}

STDMETHODIMP CandidateListUI::GetSelectionStyle(TfIntegratableCandidateListSelectionStyle* style) {
  if (!style) return E_INVALIDARG;
  *style = STYLE_ACTIVE_SELECTION;
  return S_OK;
}

// 组字中输入法要处理的键（选字数字、空格、翻页、上下）告诉搜索框别动；其余交给搜索框
STDMETHODIMP CandidateListUI::OnKeyDown(WPARAM wp, LPARAM lp, BOOL* eaten) {
  if (!eaten) return E_INVALIDARG;
  *eaten = owner_ && owner_->WantsKeyInComposition(wp, lp) ? TRUE : FALSE;
  return S_OK;
}

STDMETHODIMP CandidateListUI::ShowCandidateNumbers(BOOL* show) {
  if (!show) return E_INVALIDARG;
  *show = TRUE;
  return S_OK;
}

STDMETHODIMP CandidateListUI::FinalizeExactCompositionString() {
  if (owner_) owner_->CommitRawFromUiElement();
  return S_OK;
}

}  // namespace wubi_tsf
