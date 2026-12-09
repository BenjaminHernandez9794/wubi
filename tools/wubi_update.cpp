// 在线更新程序 wubi_update.exe
//   无参数：后台常驻（安装程序写到 HKLM\...\Run，登录时启动）。每小时看一次，距上次成功检查满 24 小时且
//           设置里开着“自动检查更新”就去 GitHub 读最新版本；有新版弹窗询问。
//   --check：手动检查（设置程序、托盘菜单调用），没有新版也会提示。
// 更新流程：下载安装包（可走镜像）→ 核对大小和 SHA256 → 以管理员身份静默安装（/S /D=安装目录）。
// 安装程序会结束本程序并在装完后重新启动它；新进程看到 UpdatePending 就提示“已更新”。

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include "settings.h"

#include <bcrypt.h>
#include <commctrl.h>
#include <shellapi.h>
#include <winhttp.h>

#include <atomic>
#include <string>
#include <thread>

#include "update_core.h"

using wubi_tsf::Settings;
using namespace wubi_update;

namespace {

const wchar_t kTitle[] = L"五笔拼音混输 更新";
HINSTANCE g_inst;

std::wstring W(const std::string& s) {
  if (s.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
  return w;
}

std::string U(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
  return s;
}

std::wstring ExeDir() {
  wchar_t buf[MAX_PATH];
  DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  std::wstring p(buf, n);
  size_t s = p.find_last_of(L"\\/");
  return s == std::wstring::npos ? L"." : p.substr(0, s);
}

ULONGLONG NowFt() {
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  return (static_cast<ULONGLONG>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}
constexpr ULONGLONG kHour = 36000000000ULL;  // FILETIME 单位 100ns

// ---------------------------------------------------------------- HTTP

struct Http {
  HINTERNET session = nullptr;
  Http() {
    std::wstring ua = L"WubiIME-Updater/" + W(WUBI_VERSION_STR);
    session = WinHttpOpen(ua.c_str(), 4 /* WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY */, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)  // Win7 没有 AUTOMATIC_PROXY
      session = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session) {
      DWORD proto = 0x00000800 | 0x00000200;  // TLS 1.2 | TLS 1.1
      WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &proto, sizeof(proto));
    }
  }
  ~Http() { if (session) WinHttpCloseHandle(session); }

  // sink 返回 false 中止；total 为 Content-Length（未知为 0）
  template <class Sink>
  bool Get(const std::string& url, int timeout_ms, Sink sink, std::wstring* err) {
    if (!session) { *err = L"无法初始化网络"; return false; }
    std::wstring wurl = W(url);
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {}, path[2048] = {};
    uc.lpszHostName = host; uc.dwHostNameLength = 256;
    uc.lpszUrlPath = path; uc.dwUrlPathLength = 2048;
    wchar_t extra[1024] = {};
    uc.lpszExtraInfo = extra; uc.dwExtraInfoLength = 1024;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) { *err = L"地址无效：" + wurl; return false; }
    WinHttpSetTimeouts(session, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    HINTERNET con = WinHttpConnect(session, host, uc.nPort, 0);
    if (!con) { *err = L"无法连接 " + std::wstring(host); return false; }
    std::wstring obj = std::wstring(path) + extra;
    HINTERNET req = WinHttpOpenRequest(con, L"GET", obj.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                       uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    bool ok = false;
    if (req) {
      const wchar_t* hdr = L"Accept: application/vnd.github+json, application/octet-stream, */*\r\n";
      if (WinHttpSendRequest(req, hdr, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
          WinHttpReceiveResponse(req, nullptr)) {
        DWORD status = 0, sz = sizeof(status);
        WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &sz, WINHTTP_NO_HEADER_INDEX);
        DWORD len = 0;
        sz = sizeof(len);
        if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &len, &sz, WINHTTP_NO_HEADER_INDEX))
          len = 0;
        if (status != 200) {
          *err = L"服务器返回 " + std::to_wstring(status) + L"（" + std::wstring(host) + L"）";
        } else {
          ok = true;
          char buf[16384];
          for (;;) {
            DWORD got = 0;
            if (!WinHttpReadData(req, buf, sizeof(buf), &got)) { ok = false; *err = L"下载中断"; break; }
            if (got == 0) break;
            if (!sink(buf, got, len)) { ok = false; if (err->empty()) *err = L"已取消"; break; }
          }
        }
      } else {
        DWORD e = GetLastError();
        *err = (e == ERROR_WINHTTP_TIMEOUT ? L"连接超时（" : L"无法访问（") + std::wstring(host) + L"，错误 " +
               std::to_wstring(e) + L"）";
      }
      WinHttpCloseHandle(req);
    }
    WinHttpCloseHandle(con);
    return ok;
  }
};

bool FetchText(Http& http, const std::string& url, std::string* out, std::wstring* err) {
  out->clear();
  return http.Get(url, 15000, [&](const char* p, DWORD n, DWORD) {
    out->append(p, n);
    return out->size() < 4 * 1024 * 1024;
  }, err);
}

// 先读 latest.json（走镜像），不行再直连 GitHub API
bool FetchLatest(const std::string& mirror, ReleaseInfo* info, std::wstring* err) {
  Http http;
  std::string body;
  std::wstring e1, e2;
  if (FetchText(http, ApplyMirror(mirror, LatestJsonUrl()), &body, &e1) && ParseLatestJson(body, info)) return true;
  if (e1.empty()) e1 = L"latest.json 格式不对";
  if (FetchText(http, ApiLatestUrl(), &body, &e2) && ParseApiRelease(body, info)) return true;
  if (e2.empty()) e2 = L"GitHub API 返回的内容无法识别";
  *err = e1 + L"\n" + e2;
  return false;
}

// ---------------------------------------------------------------- SHA256

struct Sha256 {
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE h = nullptr;
  Sha256() {
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0)
      BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0);
  }
  ~Sha256() {
    if (h) BCryptDestroyHash(h);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
  }
  void Add(const void* p, DWORD n) { if (h) BCryptHashData(h, (PUCHAR)p, n, 0); }
  std::string Hex() {
    UCHAR d[32] = {};
    if (!h || BCryptFinishHash(h, d, 32, 0) != 0) return {};
    static const char* x = "0123456789abcdef";
    std::string s;
    for (UCHAR c : d) { s += x[c >> 4]; s += x[c & 15]; }
    return s;
  }
};

std::string Lower(std::string s) {
  for (auto& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

// ---------------------------------------------------------------- 下载（带进度的对话框）

struct Download {
  ReleaseInfo info;
  std::string mirror;
  std::wstring path;          // 临时文件
  std::atomic<uint64_t> got{0};
  std::atomic<uint64_t> total{0};
  std::atomic<int> state{0};  // 0 进行中 1 成功 2 失败
  std::atomic<bool> cancel{false};
  std::wstring err;
  std::thread worker;
};

void DownloadThread(Download* d) {
  Http http;
  Sha256 sha;
  HANDLE f = CreateFileW(d->path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) { d->err = L"无法写入临时文件"; d->state = 2; return; }
  d->total = d->info.size;
  bool ok = http.Get(ApplyMirror(d->mirror, d->info.url), 30000, [&](const char* p, DWORD n, DWORD len) {
    if (d->cancel) return false;
    if (len && !d->info.size) d->total = len;
    DWORD w = 0;
    if (!WriteFile(f, p, n, &w, nullptr) || w != n) { d->err = L"写入临时文件失败"; return false; }
    sha.Add(p, n);
    d->got += n;
    return true;
  }, &d->err);
  CloseHandle(f);
  if (ok && d->info.size && d->got != d->info.size) { ok = false; d->err = L"文件大小不对，可能下载不完整"; }
  if (ok && !d->info.sha256.empty() && Lower(d->info.sha256) != sha.Hex()) {
    ok = false;
    d->err = L"文件校验（SHA256）不一致，已丢弃。镜像可能返回了错误的内容。";
  }
  if (!ok) DeleteFileW(d->path.c_str());
  d->state = ok ? 1 : 2;
}

HRESULT CALLBACK ProgressProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM, LONG_PTR ref) {
  auto* d = reinterpret_cast<Download*>(ref);
  switch (msg) {
    case TDN_CREATED:
      SendMessageW(hwnd, TDM_SET_PROGRESS_BAR_RANGE, 0, MAKELPARAM(0, 1000));
      break;
    case TDN_TIMER: {
      uint64_t g = d->got, t = d->total;
      if (t) SendMessageW(hwnd, TDM_SET_PROGRESS_BAR_POS, static_cast<WPARAM>(g * 1000 / t), 0);
      wchar_t buf[128];
      if (t) swprintf(buf, 128, L"%.1f / %.1f MB", g / 1048576.0, t / 1048576.0);
      else swprintf(buf, 128, L"%.1f MB", g / 1048576.0);
      SendMessageW(hwnd, TDM_SET_ELEMENT_TEXT, TDE_CONTENT, reinterpret_cast<LPARAM>(buf));
      if (d->state != 0) SendMessageW(hwnd, TDM_CLICK_BUTTON, IDOK, 0);
      break;
    }
    case TDN_BUTTON_CLICKED:
      if (wp == IDCANCEL) { d->cancel = true; return S_OK; }
      if (wp == IDOK && d->state == 0) return S_FALSE;  // 还没下完
      break;
  }
  return S_OK;
}

// 返回下载好的安装包路径；失败或取消返回空串
std::wstring DownloadWithProgress(HWND owner, const ReleaseInfo& info, const std::string& mirror) {
  Download d;
  d.info = info;
  d.mirror = mirror;
  wchar_t tmp[MAX_PATH];
  GetTempPathW(MAX_PATH, tmp);
  d.path = std::wstring(tmp) + L"wubi-ime-setup-" + W(info.version) + L".exe";
  d.worker = std::thread(DownloadThread, &d);

  std::wstring title = L"正在下载 v" + W(info.version);
  TASKDIALOGCONFIG c = {};
  c.cbSize = sizeof(c);
  c.hwndParent = owner;
  c.hInstance = g_inst;
  c.dwFlags = TDF_SHOW_PROGRESS_BAR | TDF_CALLBACK_TIMER | TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
  c.dwCommonButtons = TDCBF_CANCEL_BUTTON;
  c.pszWindowTitle = kTitle;
  c.pszMainInstruction = title.c_str();
  c.pszContent = L"连接中…";
  c.pfCallback = ProgressProc;
  c.lpCallbackData = reinterpret_cast<LONG_PTR>(&d);
  int btn = 0;
  TaskDialogIndirect(&c, &btn, nullptr, nullptr);
  if (d.state == 0) d.cancel = true;
  d.worker.join();
  if (d.state == 1) return d.path;
  if (!d.cancel || d.err != L"已取消") {
    std::wstring msg = L"下载失败：" + d.err;
    if (mirror.empty()) msg += L"\n\n访问 GitHub 慢的话，可以在设置 → 关于里填一个 GitHub 镜像地址。";
    MessageBoxW(owner, msg.c_str(), kTitle, MB_ICONWARNING);
  }
  return {};
}

// ---------------------------------------------------------------- 安装

std::wstring InstallDir() {
  // 本程序就在安装目录根下
  return ExeDir();
}

bool RunInstaller(const std::wstring& setup, const std::string& version) {
  std::wstring params = L"/S /D=" + InstallDir();  // /D= 必须放最后，不能加引号
  wubi_tsf::WriteSettingString(L"UpdatePending", W(version));
  SHELLEXECUTEINFOW sei = {};
  sei.cbSize = sizeof(sei);
  sei.fMask = SEE_MASK_NOASYNC;
  sei.lpVerb = L"runas";
  sei.lpFile = setup.c_str();
  sei.lpParameters = params.c_str();
  sei.nShow = SW_SHOWNORMAL;
  if (!ShellExecuteExW(&sei)) {
    wubi_tsf::WriteSettingString(L"UpdatePending", L"");
    if (GetLastError() != ERROR_CANCELLED)
      MessageBoxW(nullptr, L"无法启动安装程序。", kTitle, MB_ICONWARNING);
    return false;
  }
  return true;  // 安装程序会结束本进程，装完再启动新版
}

// ---------------------------------------------------------------- 询问

enum { kBtnUpdate = 100, kBtnLater, kBtnSkip };

HWND g_owner = nullptr;

void Offer(const ReleaseInfo& info, bool manual, const std::string& mirror) {
  std::wstring main = L"有新版本 v" + W(info.version) + L"（当前 v" + W(WUBI_VERSION_STR) + L"）";
  std::wstring notes = W(info.notes);
  if (notes.size() > 900) notes = notes.substr(0, 900) + L"…";
  if (notes.empty()) notes = L"新版本已发布。";
  TASKDIALOG_BUTTON btns[3] = {{kBtnUpdate, L"立即更新"}, {kBtnLater, L"以后再说"}, {kBtnSkip, L"跳过这个版本"}};
  TASKDIALOGCONFIG c = {};
  c.cbSize = sizeof(c);
  c.hwndParent = g_owner;
  c.hInstance = g_inst;
  c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
  c.pszWindowTitle = kTitle;
  c.pszMainIcon = TD_INFORMATION_ICON;
  c.pszMainInstruction = main.c_str();
  c.pszContent = notes.c_str();
  c.pButtons = btns;
  c.cButtons = manual ? 2 : 3;
  c.nDefaultButton = kBtnUpdate;
  c.pszFooter = L"更新会下载安装包、核对校验值后静默安装，需要管理员权限。";
  int btn = 0;
  if (FAILED(TaskDialogIndirect(&c, &btn, nullptr, nullptr))) return;
  if (btn == kBtnSkip) { wubi_tsf::WriteSettingString(L"SkipVersion", W(info.version)); return; }
  if (btn != kBtnUpdate) return;
  std::wstring setup = DownloadWithProgress(g_owner, info, mirror);
  if (!setup.empty()) RunInstaller(setup, info.version);
}

// 返回 true 表示这次检查成功联网
bool Check(bool manual) {
  // 同一时间只弹一个更新对话框
  HANDLE dlg = CreateMutexW(nullptr, FALSE, L"Local\\WubiImeUpdateDialog");
  if (!dlg) return false;
  if (WaitForSingleObject(dlg, 0) == WAIT_TIMEOUT) { CloseHandle(dlg); return false; }
  Settings s;
  s.Load();
  std::string mirror = U(s.update_mirror);
  ReleaseInfo info;
  std::wstring err;
  bool ok = FetchLatest(mirror, &info, &err);
  if (ok) {
    wubi_tsf::WriteSettingQword(L"LastUpdateCheck", NowFt());
    bool newer = CompareVersions(info.version, WUBI_VERSION_STR) > 0;
    bool skipped = !manual && W(info.version) == wubi_tsf::ReadSettingString(L"SkipVersion");
    if (newer && !skipped) Offer(info, manual, mirror);
    else if (manual)
      MessageBoxW(g_owner, (L"已经是最新版本（v" + W(WUBI_VERSION_STR) + L"）。").c_str(), kTitle, MB_ICONINFORMATION);
  } else if (manual) {
    std::wstring msg = L"检查更新失败：\n" + err;
    if (mirror.empty()) msg += L"\n\n访问 GitHub 慢的话，可以在设置 → 关于里填一个 GitHub 镜像地址。";
    MessageBoxW(g_owner, msg.c_str(), kTitle, MB_ICONWARNING);
  }
  ReleaseMutex(dlg);
  CloseHandle(dlg);
  return ok;
}

void ShowUpdatedNotice() {
  std::wstring pending = wubi_tsf::ReadSettingString(L"UpdatePending");
  if (pending.empty()) return;
  wubi_tsf::WriteSettingString(L"UpdatePending", L"");
  if (CompareVersions(U(pending), WUBI_VERSION_STR) == 0) {
    std::wstring msg = L"已更新到 v" + pending + L"。\n\n已经打开的程序重新打开（或注销一次）后用上新版本。";
    MessageBoxW(nullptr, msg.c_str(), kTitle, MB_ICONINFORMATION | MB_SETFOREGROUND);
  }
}

int Daemon() {
  HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\WubiImeUpdateDaemon");
  if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
  ShowUpdatedNotice();
  Sleep(90 * 1000);  // 登录后等网络就绪
  for (;;) {
    Settings s;
    s.Load();
    ULONGLONG last = wubi_tsf::ReadSettingQword(L"LastUpdateCheck");
    ULONGLONG now = NowFt();
    if (s.auto_update && (last == 0 || now < last || now - last >= 24 * kHour)) Check(false);
    Sleep(60 * 60 * 1000);
  }
  CloseHandle(single);
  return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmd, int) {
  g_inst = inst;
  INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS};
  InitCommonControlsEx(&icc);
  std::wstring c = cmd ? cmd : L"";
  if (c.find(L"--check") != std::wstring::npos) {
    Check(true);
    return 0;
  }
  return Daemon();
}
