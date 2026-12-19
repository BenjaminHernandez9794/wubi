#include "search_provider.h"

#include "text_service.h"

namespace wubi_tsf {

// ---------------------------------------------------------------- 候选字符串

STDMETHODIMP SearchCandidateString::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) return E_INVALIDARG;
  *ppv = nullptr;
  if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(ITfCandidateString)))
    *ppv = static_cast<ITfCandidateString*>(this);
  if (!*ppv) return E_NOINTERFACE;
  AddRef();
  return S_OK;
}

STDMETHODIMP_(ULONG) SearchCandidateString::Release() {
  LONG n = InterlockedDecrement(&refs_);
  if (n == 0) delete this;
  return n;
}

STDMETHODIMP SearchCandidateString::GetString(BSTR* str) {
  if (!str) return E_INVALIDARG;
  *str = SysAllocStringLen(text_.data(), static_cast<UINT>(text_.size()));
  return *str ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP SearchCandidateString::GetIndex(ULONG* index) {
  if (!index) return E_INVALIDARG;
  *index = index_;
  return S_OK;
}

// ---------------------------------------------------------------- 候选列表 / 枚举

STDMETHODIMP SearchCandidateList::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) return E_INVALIDARG;
  *ppv = nullptr;
  if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(ITfCandidateList)))
    *ppv = static_cast<ITfCandidateList*>(this);
  else if (IsEqualIID(riid, __uuidof(IEnumTfCandidates)))
    *ppv = static_cast<IEnumTfCandidates*>(this);
  if (!*ppv) return E_NOINTERFACE;
  AddRef();
  return S_OK;
}

STDMETHODIMP_(ULONG) SearchCandidateList::Release() {
  LONG n = InterlockedDecrement(&refs_);
  if (n == 0) delete this;
  return n;
}

STDMETHODIMP SearchCandidateList::EnumCandidates(IEnumTfCandidates** out) {
  if (!out) return E_INVALIDARG;
  *out = new SearchCandidateList(items_, 0);
  return S_OK;
}

STDMETHODIMP SearchCandidateList::GetCandidate(ULONG index, ITfCandidateString** out) {
  if (!out) return E_INVALIDARG;
  *out = nullptr;
  if (index >= items_.size()) return E_INVALIDARG;
  *out = new SearchCandidateString(index, items_[index]);
  return S_OK;
}

STDMETHODIMP SearchCandidateList::GetCandidateNum(ULONG* count) {
  if (!count) return E_INVALIDARG;
  *count = static_cast<ULONG>(items_.size());
  return S_OK;
}

STDMETHODIMP SearchCandidateList::Clone(IEnumTfCandidates** out) {
  if (!out) return E_INVALIDARG;
  *out = new SearchCandidateList(items_, pos_);
  return S_OK;
}

STDMETHODIMP SearchCandidateList::Next(ULONG count, ITfCandidateString** out, ULONG* fetched) {
  if (!out) return E_INVALIDARG;
  ULONG n = 0;
  while (n < count && pos_ < items_.size()) {
    out[n] = new SearchCandidateString(pos_, items_[pos_]);
    ++n;
    ++pos_;
  }
  if (fetched) *fetched = n;
  return n == count ? S_OK : S_FALSE;
}

STDMETHODIMP SearchCandidateList::Skip(ULONG count) {
  ULONG left = static_cast<ULONG>(items_.size()) - pos_;
  if (count > left) {
    pos_ = static_cast<ULONG>(items_.size());
    return S_FALSE;
  }
  pos_ += count;
  return S_OK;
}

// ---------------------------------------------------------------- 提供者

SearchCandidateProvider::SearchCandidateProvider(TextService* owner) : owner_(owner) {
  if (owner_) owner_->AddRef();
}

SearchCandidateProvider::~SearchCandidateProvider() {
  if (owner_) owner_->Release();
}

STDMETHODIMP SearchCandidateProvider::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) return E_INVALIDARG;
  *ppv = nullptr;
  if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(ITfFunction)) ||
      IsEqualIID(riid, __uuidof(ITfFnSearchCandidateProvider)))
    *ppv = static_cast<ITfFnSearchCandidateProvider*>(this);
  if (!*ppv) return E_NOINTERFACE;
  AddRef();
  return S_OK;
}

STDMETHODIMP_(ULONG) SearchCandidateProvider::Release() {
  LONG n = InterlockedDecrement(&refs_);
  if (n == 0) delete this;
  return n;
}

STDMETHODIMP SearchCandidateProvider::GetDisplayName(BSTR* name) {
  if (!name) return E_INVALIDARG;
  *name = SysAllocString(L"五笔拼音混输 搜索候选");
  return *name ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP SearchCandidateProvider::GetSearchCandidates(BSTR query, BSTR, ITfCandidateList** out) {
  if (!out) return E_INVALIDARG;
  *out = nullptr;
  if (!owner_) return E_FAIL;
  std::wstring q = query ? std::wstring(query, SysStringLen(query)) : std::wstring();
  std::vector<std::wstring> items = owner_->SearchCandidates(q);
  *out = new SearchCandidateList(std::move(items));
  return S_OK;
}

// ---------------------------------------------------------------- 过滤

std::vector<std::wstring> FilterSearchCandidates(const std::vector<std::wstring>& in, size_t limit) {
  std::vector<std::wstring> out;
  for (const auto& s : in) {
    if (s.empty()) continue;
    bool skip = false;
    for (const auto& kept : out) {
      // 已有更靠前的候选和它互为前缀：留靠前（更可能）的那个
      if (s.compare(0, kept.size(), kept) == 0 || kept.compare(0, s.size(), s) == 0) {
        skip = true;
        break;
      }
    }
    if (skip) continue;
    out.push_back(s);
    if (out.size() >= limit) break;
  }
  return out;
}

}  // namespace wubi_tsf
