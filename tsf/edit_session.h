// 通用编辑会话：把一个 lambda 包成 ITfEditSession。
#pragma once

#include <functional>

#include "globals.h"

namespace wubi_tsf {

class EditSession : public ITfEditSession {
 public:
  using Fn = std::function<HRESULT(TfEditCookie)>;
  explicit EditSession(Fn fn) : fn_(std::move(fn)) { DllAddRef(); }

  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
    if (!ppv) return E_INVALIDARG;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(ITfEditSession))) {
      *ppv = static_cast<ITfEditSession*>(this);
      AddRef();
      return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
  STDMETHODIMP_(ULONG) Release() override {
    LONG n = InterlockedDecrement(&refs_);
    if (n == 0) delete this;
    return n;
  }
  STDMETHODIMP DoEditSession(TfEditCookie ec) override { return fn_(ec); }

  // 发起编辑会话。flags 例如 TF_ES_SYNC | TF_ES_READWRITE
  static HRESULT Run(ITfContext* context, TfClientId client, DWORD flags, Fn fn) {
    if (!context) return E_FAIL;
    auto* s = new EditSession(std::move(fn));
    HRESULT hr_session = E_FAIL;
    HRESULT hr = context->RequestEditSession(client, s, flags, &hr_session);
    s->Release();
    return FAILED(hr) ? hr : hr_session;
  }

 private:
  virtual ~EditSession() { DllRelease(); }
  LONG refs_ = 1;
  Fn fn_;
};

}  // namespace wubi_tsf
