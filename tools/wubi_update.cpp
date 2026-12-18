// 在线更新程序 wubi_update.exe
//   无参数：后台常驻（安装程序写到 HKLM\...\Run，登录时启动）。每小时看一次，距上次成功检查满 24 小时且
//           设置里开着“自动检查更新”就去 GitHub 读最新版本；有新版弹窗询问。
//   --check：手动检查（设置程序、托盘菜单调用），没有新版也会提示。
// 更新流程：下载安装包（可走镜像）→ 核对大小和 SHA256 → 以管理员身份静默安装（/S /D=安装目录）。
// 安装程序会结束本程序并在装完后重新启动它；新进程看到 UpdatePending 就提示“已更新”。
// 在线词库（设置里“每天自动更新词库”，默认开）：读 releases/download/dicts/dicts.json，有新版就在后台静默下载
// 三个 .bin.gz → 核对 SHA256 → 解压再核对 → 试加载 → 放到 %LOCALAPPDATA%\WubiIME\dicts\<版本> → 写 HKCU DictDir。
// 输入法 DLL 看到 DictDir 变了，在不组字的时候换上新词库，不用重启。

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include "settings.h"

#include <aclapi.h>
#include <bcrypt.h>
#include <commctrl.h>
#include <sddl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <string>
#include <thread>

#include "update_core.h"
#include "wubi/engine.h"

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

// ---------------------------------------------------------------- 在线词库

std::wstring DictRoot() {
  wchar_t* p = nullptr;
  std::wstring dir;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &p)) && p) dir = p;
  if (p) CoTaskMemFree(p);
  return dir.empty() ? dir : dir + L"\\WubiIME\\dicts";
}

// 搜索框、开始菜单等应用容器进程也要能读词库：给 ALL APPLICATION PACKAGES 读权限（子项继承）
void GrantAppContainerRead(const std::wstring& path) {
  PSID sid = nullptr;
  if (!ConvertStringSidToSidW(L"S-1-15-2-1", &sid)) return;
  PACL old_acl = nullptr, new_acl = nullptr;
  PSECURITY_DESCRIPTOR sd = nullptr;
  if (GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &old_acl,
                            nullptr, &sd) == ERROR_SUCCESS) {
    EXPLICIT_ACCESSW ea = {};
    ea.grfAccessPermissions = GENERIC_READ | GENERIC_EXECUTE;
    ea.grfAccessMode = GRANT_ACCESS;
    ea.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    ea.Trustee.ptstrName = static_cast<LPWSTR>(sid);
    if (SetEntriesInAclW(1, &ea, old_acl, &new_acl) == ERROR_SUCCESS) {
      SetNamedSecurityInfoW(const_cast<LPWSTR>(path.c_str()), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr,
                            nullptr, new_acl, nullptr);
      LocalFree(new_acl);
    }
    LocalFree(sd);
  }
  LocalFree(sid);
}

// 删除目录（正被输入法映射的文件删不掉，留到下次）
bool RemoveTree(const std::wstring& dir) {
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      std::wstring n = fd.cFileName;
      if (n == L"." || n == L"..") continue;
      std::wstring p = dir + L"\\" + n;
      if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveTree(p);
      else { SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL); DeleteFileW(p.c_str()); }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  return RemoveDirectoryW(dir.c_str()) != 0;
}

bool WriteWholeFile(const std::wstring& path, const std::string& data) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  size_t off = 0;
  bool ok = true;
  while (off < data.size() && ok) {
    DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - off, 1u << 20)), w = 0;
    ok = WriteFile(f, data.data() + off, chunk, &w, nullptr) && w == chunk;
    off += chunk;
  }
  CloseHandle(f);
  return ok;
}

bool ReadWholeFile(const std::wstring& path, std::string* out, uint64_t limit) {
  HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (f == INVALID_HANDLE_VALUE) return false;
  LARGE_INTEGER sz;
  bool ok = GetFileSizeEx(f, &sz) && static_cast<uint64_t>(sz.QuadPart) <= limit;
  if (ok) {
    out->assign(static_cast<size_t>(sz.QuadPart), '\0');
    size_t off = 0;
    while (ok && off < out->size()) {
      DWORD chunk = static_cast<DWORD>(std::min<size_t>(out->size() - off, 1u << 20)), r = 0;
      ok = ReadFile(f, &(*out)[off], chunk, &r, nullptr) && r == chunk;
      off += chunk;
    }
  }
  CloseHandle(f);
  return ok;
}

std::string HashHex(const std::string& data) {
  Sha256 h;
  size_t off = 0;
  while (off < data.size()) {
    DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - off, 1u << 20));
    h.Add(data.data() + off, chunk);
    off += chunk;
  }
  return h.Hex();
}

// 先走镜像，失败再直连
bool FetchBlob(Http& http, const std::string& mirror, const std::string& url, uint64_t limit, std::string* out,
               std::wstring* err) {
  auto get = [&](const std::string& u) {
    out->clear();
    err->clear();
    return http.Get(u, 60000, [&](const char* p, DWORD n, DWORD) {
      out->append(p, n);
      return out->size() <= limit;
    }, err);
  };
  if (get(ApplyMirror(mirror, url))) return true;
  return !NormalizeMirror(mirror).empty() && get(url);
}

void DictLog(const std::wstring& msg) {
  wubi_tsf::WriteSettingString(L"DictLastError", msg);
}

// 返回 true 表示联网检查成功（无论有没有新词库）
bool CheckDicts() {
  HANDLE mtx = CreateMutexW(nullptr, FALSE, L"Local\\WubiImeDictUpdate");
  if (!mtx) return false;
  if (WaitForSingleObject(mtx, 0) == WAIT_TIMEOUT) { CloseHandle(mtx); return false; }
  struct Release { HANDLE h; ~Release() { ReleaseMutex(h); CloseHandle(h); } } rel{mtx};

  Settings s;
  s.Load();
  const std::string mirror = U(s.update_mirror);
  Http http;
  std::string body;
  std::wstring err;
  DictManifest m;
  if (!FetchBlob(http, mirror, DictsJsonUrl(), 1 << 20, &body, &err)) { DictLog(L"读取 dicts.json 失败：" + err); return false; }
  if (!ParseDictManifest(body, &m)) { DictLog(L"dicts.json 格式不对"); return false; }
  // LastDictCheck 只在检查完成（已是最新或换好新词库）时写；失败的话常驻进程下个小时再试
  auto done = [] { wubi_tsf::WriteSettingQword(L"LastDictCheck", NowFt()); };
  if (m.format != kDictFormat) { DictLog(L"词库格式 " + std::to_wstring(m.format) + L" 需要新版输入法"); done(); return true; }
  const std::string local = U(wubi_tsf::ReadSettingString(L"DictVersion"));
  if (CompareDictVersions(m.version, local) <= 0 && !wubi_tsf::OnlineDictDir().empty()) { DictLog(L""); done(); return true; }

  const std::wstring root = DictRoot();
  if (root.empty()) { DictLog(L"找不到 LocalAppData"); return false; }
  SHCreateDirectoryExW(nullptr, root.c_str(), nullptr);
  GrantAppContainerRead(root);
  // 同一版本下载到一半失败时保留 .part 里已经校验过的文件，下次只补缺的
  const std::wstring part = root + L"\\" + W(m.version) + L".part";
  CreateDirectoryW(part.c_str(), nullptr);
  if (GetFileAttributesW(part.c_str()) == INVALID_FILE_ATTRIBUTES) { DictLog(L"无法创建 " + part); return false; }

  for (const auto& f : m.files) {
    const std::wstring target = part + L"\\" + W(f.name);
    std::string raw;
    if (ReadWholeFile(target, &raw, f.raw_size + 1) && raw.size() == f.raw_size && HashHex(raw) == Lower(f.raw_sha256))
      continue;  // 上次已经下好
    std::string gz;
    bool got = false;
    for (int attempt = 0; attempt < 3 && !got; ++attempt) {  // github.com 偶尔连不上，重试几次
      if (attempt) Sleep(5000 * attempt);
      got = FetchBlob(http, mirror, f.url, f.size + 1, &gz, &err);
      if (got && (gz.size() != f.size || HashHex(gz) != Lower(f.sha256))) { got = false; err = L"校验不一致"; }
    }
    if (!got) { DictLog(L"下载 " + W(f.name) + L" 失败：" + err); return false; }
    if (!Gunzip(gz, &raw, f.raw_size) || raw.size() != f.raw_size || HashHex(raw) != Lower(f.raw_sha256)) {
      DictLog(W(f.name) + L" 解压失败");
      return false;
    }
    gz.clear();
    gz.shrink_to_fit();
    if (!WriteWholeFile(target, raw)) { DictLog(L"写入 " + W(f.name) + L" 失败"); return false; }
  }
  {  // 试加载一遍，确认引擎能用
    wubi::Engine e;
    std::string lerr;
    if (!e.Load(U(part), &lerr) || !e.traditional_available()) {
      DictLog(L"新词库无法加载：" + W(lerr));
      RemoveTree(part);
      return false;
    }
  }
  std::wstring dest = root + L"\\" + W(m.version);
  if (GetFileAttributesW(dest.c_str()) != INVALID_FILE_ATTRIBUTES && !RemoveTree(dest))
    dest += L"-" + std::to_wstring(GetTickCount64());  // 旧的同名目录还被占用
  if (!MoveFileExW(part.c_str(), dest.c_str(), 0)) { DictLog(L"无法重命名词库目录"); RemoveTree(part); return false; }

  const std::wstring previous = wubi_tsf::ReadSettingString(L"DictDir");
  wubi_tsf::WriteSettingString(L"DictVersion", W(m.version));
  wubi_tsf::WriteSettingString(L"DictLabel", W(m.label));
  wubi_tsf::WriteSettingString(L"DictDir", dest);  // 最后写：输入法看到它就换词库
  DictLog(L"");
  done();

  // 清理：只留新目录和上一个（正在运行的程序可能还映射着它，下次再删）
  WIN32_FIND_DATAW fd;
  HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      std::wstring n = fd.cFileName;
      if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || n == L"." || n == L"..") continue;
      std::wstring p = root + L"\\" + n;
      if (_wcsicmp(p.c_str(), dest.c_str()) == 0 || _wcsicmp(p.c_str(), previous.c_str()) == 0) continue;
      RemoveTree(p);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
  }
  return true;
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
    ULONGLONG dlast = wubi_tsf::ReadSettingQword(L"LastDictCheck");
    // 还没有在线词库（首次安装、上次没下完）就每小时试一次，有了之后每天检查一次
    bool no_dict = wubi_tsf::OnlineDictDir().empty();
    if (s.auto_dict_update && (no_dict || dlast == 0 || now < dlast || now - dlast >= 24 * kHour)) CheckDicts();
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
  wubi_tsf::GrantAppContainerReadAccess();
  if (c.find(L"--dicts") != std::wstring::npos) {  // 只更新词库（静默）
    return CheckDicts() ? 0 : 1;
  }
  if (c.find(L"--check") != std::wstring::npos) {
    // 手动检查：词库在后台线程静默更新，程序更新照常弹窗
    std::thread dicts([] { CheckDicts(); });
    Check(true);
    dicts.join();
    return 0;
  }
  return Daemon();
}
