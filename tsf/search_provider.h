// 搜索框集成（ITfFnSearchCandidateProvider）：开始菜单 / Windows 搜索在 UIless 模式下
// 向输入法要候选，内联显示在搜索框下面，并把候选当作搜索词的备选一起去搜。
#pragma once

#include <ctffunc.h>

#include <string>
#include <vector>

#include "globals.h"

namespace wubi_tsf {

class TextService;

// 一个候选字符串
class SearchCandidateString : public ITfCandidateString {
 public:
  SearchCandidateString(ULONG index, std::wstring text) : index_(index), text_(std::move(text)) {}
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
  STDMETHODIMP_(ULONG) Release() override;
  STDMETHODIMP GetString(BSTR* str) override;
  STDMETHODIMP GetIndex(ULONG* index) override;

 private:
  virtual ~SearchCandidateString() = default;
  LONG refs_ = 1;
  ULONG index_;
  std::wstring text_;
};

// 候选列表（也实现枚举器，GetEnum 时克隆一份）
class SearchCandidateList : public ITfCandidateList, public IEnumTfCandidates {
 public:
  explicit SearchCandidateList(std::vector<std::wstring> items, ULONG pos = 0)
      : items_(std::move(items)), pos_(pos) {}
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
  STDMETHODIMP_(ULONG) Release() override;
  // ITfCandidateList
  STDMETHODIMP EnumCandidates(IEnumTfCandidates** out) override;
  STDMETHODIMP GetCandidate(ULONG index, ITfCandidateString** out) override;
  STDMETHODIMP GetCandidateNum(ULONG* count) override;
  STDMETHODIMP SetResult(ULONG, TfCandidateResult) override { return S_OK; }
  // IEnumTfCandidates
  STDMETHODIMP Clone(IEnumTfCandidates** out) override;
  STDMETHODIMP Next(ULONG count, ITfCandidateString** out, ULONG* fetched) override;
  STDMETHODIMP Reset() override { pos_ = 0; return S_OK; }
  STDMETHODIMP Skip(ULONG count) override;

 private:
  virtual ~SearchCandidateList() = default;
  LONG refs_ = 1;
  std::vector<std::wstring> items_;
  ULONG pos_;
};

class SearchCandidateProvider : public ITfFnSearchCandidateProvider {
 public:
  explicit SearchCandidateProvider(TextService* owner);
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&refs_); }
  STDMETHODIMP_(ULONG) Release() override;
  // ITfFunction
  STDMETHODIMP GetDisplayName(BSTR* name) override;
  // ITfFnSearchCandidateProvider
  STDMETHODIMP GetSearchCandidates(BSTR query, BSTR app_id, ITfCandidateList** out) override;
  STDMETHODIMP SetResult(BSTR, BSTR, BSTR) override { return S_OK; }

 private:
  virtual ~SearchCandidateProvider();
  LONG refs_ = 1;
  TextService* owner_;
};

// 搜索用候选：去重、去掉互为前缀的（“北京大学”和“北京”只留一个），最多 limit 个
std::vector<std::wstring> FilterSearchCandidates(const std::vector<std::wstring>& in, size_t limit);

}  // namespace wubi_tsf
