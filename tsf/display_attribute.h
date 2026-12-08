// 组字串的显示属性：薄荷色点线下划线（UI 稿“组字”）。
#pragma once

#include "globals.h"

namespace wubi_tsf {

class DisplayAttributeInfo : public ITfDisplayAttributeInfo {
 public:
  DisplayAttributeInfo();

  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override;
  STDMETHODIMP_(ULONG) Release() override;

  STDMETHODIMP GetGUID(GUID* guid) override;
  STDMETHODIMP GetDescription(BSTR* desc) override;
  STDMETHODIMP GetAttributeInfo(TF_DISPLAYATTRIBUTE* attr) override;
  STDMETHODIMP SetAttributeInfo(const TF_DISPLAYATTRIBUTE* attr) override;
  STDMETHODIMP Reset() override;

 private:
  virtual ~DisplayAttributeInfo();
  LONG refs_ = 1;
};

class EnumDisplayAttributeInfo : public IEnumTfDisplayAttributeInfo {
 public:
  EnumDisplayAttributeInfo();

  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override;
  STDMETHODIMP_(ULONG) Release() override;

  STDMETHODIMP Clone(IEnumTfDisplayAttributeInfo** out) override;
  STDMETHODIMP Next(ULONG count, ITfDisplayAttributeInfo** infos, ULONG* fetched) override;
  STDMETHODIMP Reset() override;
  STDMETHODIMP Skip(ULONG count) override;

 private:
  virtual ~EnumDisplayAttributeInfo();
  LONG refs_ = 1;
  ULONG index_ = 0;
};

}  // namespace wubi_tsf
