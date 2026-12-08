#include "display_attribute.h"

namespace wubi_tsf {

namespace {
TF_DISPLAYATTRIBUTE InputAttribute() {
  TF_DISPLAYATTRIBUTE a = {};
  a.crText.type = TF_CT_NONE;
  a.crBk.type = TF_CT_NONE;
  a.lsStyle = TF_LS_DOT;
  a.fBoldLine = FALSE;
  a.crLine.type = TF_CT_COLORREF;
  a.crLine.cr = RGB(0x2D, 0xB3, 0x9E);
  a.bAttr = TF_ATTR_INPUT;
  return a;
}
}  // namespace

// ---------------------------------------------------------------- DisplayAttributeInfo

DisplayAttributeInfo::DisplayAttributeInfo() { DllAddRef(); }
DisplayAttributeInfo::~DisplayAttributeInfo() { DllRelease(); }

STDMETHODIMP DisplayAttributeInfo::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) return E_INVALIDARG;
  if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(ITfDisplayAttributeInfo))) {
    *ppv = static_cast<ITfDisplayAttributeInfo*>(this);
    AddRef();
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}
STDMETHODIMP_(ULONG) DisplayAttributeInfo::AddRef() { return InterlockedIncrement(&refs_); }
STDMETHODIMP_(ULONG) DisplayAttributeInfo::Release() {
  LONG n = InterlockedDecrement(&refs_);
  if (n == 0) delete this;
  return n;
}

STDMETHODIMP DisplayAttributeInfo::GetGUID(GUID* guid) {
  if (!guid) return E_INVALIDARG;
  *guid = GUID_WubiDisplayAttrInput;
  return S_OK;
}
STDMETHODIMP DisplayAttributeInfo::GetDescription(BSTR* desc) {
  if (!desc) return E_INVALIDARG;
  *desc = SysAllocString(L"五笔组字");
  return *desc ? S_OK : E_OUTOFMEMORY;
}
STDMETHODIMP DisplayAttributeInfo::GetAttributeInfo(TF_DISPLAYATTRIBUTE* attr) {
  if (!attr) return E_INVALIDARG;
  *attr = InputAttribute();
  return S_OK;
}
STDMETHODIMP DisplayAttributeInfo::SetAttributeInfo(const TF_DISPLAYATTRIBUTE*) { return E_NOTIMPL; }
STDMETHODIMP DisplayAttributeInfo::Reset() { return S_OK; }

// ---------------------------------------------------------------- EnumDisplayAttributeInfo

EnumDisplayAttributeInfo::EnumDisplayAttributeInfo() { DllAddRef(); }
EnumDisplayAttributeInfo::~EnumDisplayAttributeInfo() { DllRelease(); }

STDMETHODIMP EnumDisplayAttributeInfo::QueryInterface(REFIID riid, void** ppv) {
  if (!ppv) return E_INVALIDARG;
  if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(IEnumTfDisplayAttributeInfo))) {
    *ppv = static_cast<IEnumTfDisplayAttributeInfo*>(this);
    AddRef();
    return S_OK;
  }
  *ppv = nullptr;
  return E_NOINTERFACE;
}
STDMETHODIMP_(ULONG) EnumDisplayAttributeInfo::AddRef() { return InterlockedIncrement(&refs_); }
STDMETHODIMP_(ULONG) EnumDisplayAttributeInfo::Release() {
  LONG n = InterlockedDecrement(&refs_);
  if (n == 0) delete this;
  return n;
}

STDMETHODIMP EnumDisplayAttributeInfo::Clone(IEnumTfDisplayAttributeInfo** out) {
  if (!out) return E_INVALIDARG;
  auto* e = new EnumDisplayAttributeInfo();
  e->index_ = index_;
  *out = e;
  return S_OK;
}

STDMETHODIMP EnumDisplayAttributeInfo::Next(ULONG count, ITfDisplayAttributeInfo** infos, ULONG* fetched) {
  if (!infos) return E_INVALIDARG;
  ULONG n = 0;
  while (n < count && index_ < 1) {
    infos[n++] = new DisplayAttributeInfo();
    ++index_;
  }
  if (fetched) *fetched = n;
  return n == count ? S_OK : S_FALSE;
}
STDMETHODIMP EnumDisplayAttributeInfo::Reset() { index_ = 0; return S_OK; }
STDMETHODIMP EnumDisplayAttributeInfo::Skip(ULONG count) {
  index_ += count;
  return index_ <= 1 ? S_OK : S_FALSE;
}

}  // namespace wubi_tsf
