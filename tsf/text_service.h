// TSF 文本服务：接收按键交给 wubi::Engine，把组字串写进应用、候选画在 CandidateWindow 上。
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "candidate_window.h"
#include "globals.h"
#include "settings.h"
#include "status_window.h"
#include "ui_element.h"
#include "wubi/engine.h"

namespace wubi_tsf {

class LangBarButton;

class TextService : public ITfTextInputProcessorEx,
                    public ITfThreadMgrEventSink,
                    public ITfKeyEventSink,
                    public ITfCompositionSink,
                    public ITfDisplayAttributeProvider,
                    public ITfCompartmentEventSink,
                    public ITfFunctionProvider {
 public:
  TextService();

  // IUnknown
  STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
  STDMETHODIMP_(ULONG) AddRef() override;
  STDMETHODIMP_(ULONG) Release() override;

  // ITfTextInputProcessor(Ex)
  STDMETHODIMP Activate(ITfThreadMgr* thread_mgr, TfClientId client_id) override;
  STDMETHODIMP ActivateEx(ITfThreadMgr* thread_mgr, TfClientId client_id, DWORD flags) override;
  STDMETHODIMP Deactivate() override;

  // ITfThreadMgrEventSink
  STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr*) override { return S_OK; }
  STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr*) override { return S_OK; }
  STDMETHODIMP OnSetFocus(ITfDocumentMgr* focus, ITfDocumentMgr* prev) override;
  STDMETHODIMP OnPushContext(ITfContext*) override { return S_OK; }
  STDMETHODIMP OnPopContext(ITfContext*) override { return S_OK; }

  // ITfKeyEventSink
  STDMETHODIMP OnSetFocus(BOOL foreground) override;
  STDMETHODIMP OnTestKeyDown(ITfContext* ctx, WPARAM wp, LPARAM lp, BOOL* eaten) override;
  STDMETHODIMP OnKeyDown(ITfContext* ctx, WPARAM wp, LPARAM lp, BOOL* eaten) override;
  STDMETHODIMP OnTestKeyUp(ITfContext* ctx, WPARAM wp, LPARAM lp, BOOL* eaten) override;
  STDMETHODIMP OnKeyUp(ITfContext* ctx, WPARAM wp, LPARAM lp, BOOL* eaten) override;
  STDMETHODIMP OnPreservedKey(ITfContext*, REFGUID, BOOL* eaten) override {
    *eaten = FALSE;
    return S_OK;
  }

  // ITfCompositionSink
  STDMETHODIMP OnCompositionTerminated(TfEditCookie ec, ITfComposition* composition) override;

  // ITfDisplayAttributeProvider
  STDMETHODIMP EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** out) override;
  STDMETHODIMP GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo** out) override;

  // ITfCompartmentEventSink
  STDMETHODIMP OnChange(REFGUID guid) override;

  // ITfFunctionProvider（搜索框集成）
  STDMETHODIMP GetType(GUID* guid) override;
  STDMETHODIMP GetDescription(BSTR* desc) override;
  STDMETHODIMP GetFunction(REFGUID guid, REFIID riid, IUnknown** out) override;

  // 搜索框要的候选：组字中用当前编码，否则按 query 里的编码查
  std::vector<std::wstring> SearchCandidates(const std::wstring& query);
  // 搜索框先问输入法要不要这个键（组字中输入法要处理的键，搜索框就别动）
  bool WantsKeyInComposition(WPARAM wp, LPARAM lp) const;
  // 搜索框要求按编码原样上屏
  void CommitRawFromUiElement();

  // 供语言栏按钮调用
  bool ascii_mode() const { return engine_.ascii_mode(); }
  const Settings& settings() const { return settings_; }
  void ToggleAscii();
  void ApplyMenuCommand(UINT id);
  HWND menu_owner() const;
  void ShowLangMenu(POINT pt);
  // 候选列表 UI 元素回调（UIless 程序）
  void OnUiElementShow(bool show);
  void OnUiElementSelect(int index);
  void OnUiElementAbort();

 private:
  virtual ~TextService();

  enum class KeyAction { None, Engine, ToggleShape, TogglePunct, ToggleTraditional, SetMode, Swallow };
  struct KeyPlan {
    KeyAction action = KeyAction::None;
    wubi::KeyEvent key;
    wubi::InputMode mode = wubi::InputMode::Mixed;
  };
  KeyPlan PlanKey(WPARAM wp, LPARAM lp) const;

  // 把引擎结果写进文档（在编辑会话里调用）
  void ApplyResult(ITfContext* ctx, const wubi::KeyResult& r);
  void UpdateDocument(TfEditCookie ec, ITfContext* ctx, const std::wstring& commit, RECT* caret,
                      bool* have_caret);
  bool StartComposition(TfEditCookie ec, ITfContext* ctx);
  void SetCompositionText(TfEditCookie ec, ITfContext* ctx, const std::wstring& text, bool attr);
  void EndComposition(TfEditCookie ec, ITfContext* ctx);
  bool CaretRect(TfEditCookie ec, ITfContext* ctx, RECT* rc);
  void OnCandidateClick(int action);
  void CommitRawAndReset(ITfContext* ctx);
  void SettingsChanged();

  bool InitKeySink();
  void UninitKeySink();
  bool InitThreadMgrSink();
  void UninitThreadMgrSink();
  bool InitCompartmentSink();
  void UninitCompartmentSink();
  void SetOpenClose(bool open);
  bool GetOpenClose();
  bool LoadEngine();
  void ReloadDictsIfChanged();
  std::wstring dict_dir_;            // 当前词库目录
  bool dict_check_pending_ = false;  // 注册表变过但当时在组字，稍后再看词库目录

  LONG refs_ = 1;
  ComPtr<ITfThreadMgr> thread_mgr_;
  TfClientId client_id_ = TF_CLIENTID_NULL;
  DWORD thread_mgr_cookie_ = TF_INVALID_COOKIE;
  DWORD compartment_cookie_ = TF_INVALID_COOKIE;
  TfGuidAtom input_attr_atom_ = TF_INVALID_GUIDATOM;

  ComPtr<ITfComposition> composition_;
  ComPtr<ITfContext> composition_context_;

  wubi::Engine engine_;
  bool engine_loaded_ = false;
  bool function_provider_advised_ = false;
  Settings settings_;
  CandidateWindow candidates_;
  LangBarButton* langbar_ = nullptr;

  bool shift_pending_ = false;      // Shift 按下后没有按别的键：松开时切中英
  bool updating_openclose_ = false;
  bool user_ascii_ = false;         // 用户自己选的中英状态（Shift / 托盘），切换输入框时恢复
  HWND doc_hwnd_ = nullptr;         // 当前文档所在窗口，候选窗挂在它下面
  void RestoreUserAscii();
  void CheckSettings();
  void CheckInputScope(ITfDocumentMgr* focus);  // 密码/邮箱/数字框等自动切英文                 // 设置程序改过注册表后重新读取
  void UpdateStatus();                  // 刷新悬浮状态条
  void ShowSwitchHint(const std::wstring& text);
  void OnStatusAction(int action, POINT pt);
  HWND FocusWindow();
  void ShowCandidates(const RECT& caret);
  void HideCandidates();
  void UpdateUiElement();
  void EndUiElement();
  CandidateListUI* ui_ = nullptr;
  DWORD ui_id_ = 0;
  bool ui_began_ = false;
  RECT last_caret_ = {};
  StatusBar status_;
  HintWindow hint_;
  ULONGLONG settings_stamp_ = 0;
  bool focused_ = false;
  bool foreground_ = true;
  void UpdateDocWindow(TfEditCookie ec, ITfContext* ctx);
};

}  // namespace wubi_tsf
