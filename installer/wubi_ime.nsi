; 五笔拼音混输 安装程序（NSIS 3，Unicode）
; 用法：makensis -DVERSION=0.3.0 -DSRC=<打包目录> -DOUT=<输出 exe> installer/wubi_ime.nsi
; 打包目录布局：x64\wubi_tsf.dll  x86\wubi_tsf.dll  data\*  wubi_settings.exe  wubi_update.exe
; 安装布局（v0.5.1 起）：
;   TSF DLL  → C:\Windows\System32\IME\WubiIME\wubi_tsf.dll（64 位）、C:\Windows\SysWOW64\IME\WubiIME\wubi_tsf.dll（32 位）
;              CS2 等开启 Trusted Mode 的游戏只加载系统目录下的输入法 DLL（同时还要求代码签名）
;   其余文件 → $INSTDIR（默认 Program Files\WubiIME）：data\、wubi_settings.exe、wubi_update.exe
;   DLL 通过 HKLM\Software\WubiIME\InstallDir 找到 $INSTDIR

Unicode true
!include "MUI2.nsh"
!include "x64.nsh"
!include "LogicLib.nsh"

!ifndef VERSION
  !define VERSION "0.3.0"
!endif
!ifndef SRC
  !define SRC "..\pkg"
!endif
!ifndef OUT
  !define OUT "wubi-ime-setup-${VERSION}.exe"
!endif

!define APPNAME "五笔拼音混输"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\WubiIME"
!define CLSID "{65865558-87CC-41FD-A1FB-093CC8658D9C}"

Name "${APPNAME} ${VERSION}"
OutFile "${OUT}"
InstallDir "$PROGRAMFILES64\WubiIME"
InstallDirRegKey HKLM "${UNINST_KEY}" "InstallLocation"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=2052 "ProductName" "${APPNAME}"
VIAddVersionKey /LANG=2052 "FileDescription" "${APPNAME} 安装程序"
VIAddVersionKey /LANG=2052 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=2052 "LegalCopyright" "MIT / Apache-2.0（词库）"

!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\wubi_settings.exe"
!define MUI_FINISHPAGE_RUN_TEXT "打开设置"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
!define MUI_FINISHPAGE_TEXT "安装完成。按 Win+空格 切换到“${APPNAME}”。$\r$\n$\r$\n已经打开的程序需要重新启动才会用上新版本。"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"

!define SUBDIR "IME\WubiIME"

; 64 位系统：$WINDIR\Sysnative 是 64 位 regsvr32（安装程序本身是 32 位；需在文件重定向开启时调用）
!macro RegDll ARCH DLL UNREG
  ${If} ${RunningX64}
    ${If} "${ARCH}" == "x64"
      ExecWait '"$WINDIR\Sysnative\regsvr32.exe" /s ${UNREG} "${DLL}"'
    ${Else}
      ExecWait '"$WINDIR\SysWOW64\regsvr32.exe" /s ${UNREG} "${DLL}"'
    ${EndIf}
  ${ElseIf} "${ARCH}" == "x86"
    ExecWait '"$SYSDIR\regsvr32.exe" /s ${UNREG} "${DLL}"'
  ${EndIf}
!macroend

; 正被程序占用的 DLL 不能删：先改名，重启后删除
!macro DropDll PATH
  ${If} ${FileExists} "${PATH}"
    ClearErrors
    Delete "${PATH}"
    ${If} ${Errors}
      System::Call 'kernel32::GetTickCount() i .r0'
      Rename "${PATH}" "${PATH}.old$0"
      Delete /REBOOTOK "${PATH}.old$0"
    ${EndIf}
  ${EndIf}
!macroend

; 把 SRC\ARCH\wubi_tsf.dll 放进 DIR（DIR 是真实路径；调用方负责关闭/打开文件重定向）
!macro PutDll ARCH DIR
  CreateDirectory "${DIR}"
  Delete "${DIR}\wubi_tsf.dll.old*"
  !insertmacro DropDll "${DIR}\wubi_tsf.dll"
  SetOutPath "${DIR}"
  File "${SRC}\${ARCH}\wubi_tsf.dll"
!macroend

Section "安装"
  SetShellVarContext all
  ${If} ${RunningX64}
    SetRegView 64
  ${EndIf}

  ; 0.5.0 及以前把 DLL 装在 $INSTDIR\x64、$INSTDIR\x86：删掉（占用中的改名，重启后删）。
  ; 不先反注册：同一个 CLSID 稍后从系统目录重新注册，InprocServer32 直接改指新位置，输入法列表不受影响
  !insertmacro DropDll "$INSTDIR\x64\wubi_tsf.dll"
  !insertmacro DropDll "$INSTDIR\x86\wubi_tsf.dll"
  Delete "$INSTDIR\x64\wubi_tsf.dll.old*"
  Delete "$INSTDIR\x86\wubi_tsf.dll.old*"
  RMDir "$INSTDIR\x64"
  RMDir "$INSTDIR\x86"

  ; TSF DLL 装进系统目录
  ${If} ${RunningX64}
    ${DisableX64FSRedirection}
    !insertmacro PutDll "x64" "$WINDIR\System32\${SUBDIR}"
    ${EnableX64FSRedirection}
    !insertmacro PutDll "x86" "$WINDIR\SysWOW64\${SUBDIR}"
  ${Else}
    !insertmacro PutDll "x86" "$SYSDIR\${SUBDIR}"
  ${EndIf}

  ; 更新程序、设置程序正在运行时不能覆盖：先结束（设置是即时保存的，不会丢）
  nsExec::Exec 'taskkill /F /IM wubi_update.exe'
  nsExec::Exec 'taskkill /F /IM wubi_settings.exe'
  Sleep 300

  SetOutPath "$INSTDIR\data"
  File "${SRC}\data\*.*"
  SetOutPath "$INSTDIR"
  File "${SRC}\wubi_settings.exe"
  File "${SRC}\wubi_update.exe"
  WriteUninstaller "$INSTDIR\uninstall.exe"

  ; UWP 程序、开始菜单搜索在 AppContainer 里运行，需要读权限
  nsExec::Exec 'icacls "$INSTDIR" /grant *S-1-15-2-1:(OI)(CI)RX /T /Q'

  ; DLL 回指安装目录（读 data\ 和设置/更新程序）；先写再注册
  WriteRegStr HKLM "Software\WubiIME" "InstallDir" "$INSTDIR"

  ${If} ${RunningX64}
    !insertmacro RegDll "x64" "$WINDIR\System32\${SUBDIR}\wubi_tsf.dll" ""
    !insertmacro RegDll "x86" "$WINDIR\SysWOW64\${SUBDIR}\wubi_tsf.dll" ""
  ${Else}
    !insertmacro RegDll "x86" "$SYSDIR\${SUBDIR}\wubi_tsf.dll" ""
  ${EndIf}

  CreateShortCut "$SMPROGRAMS\${APPNAME} 设置.lnk" "$INSTDIR\wubi_settings.exe"

  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${APPNAME}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "WubiIME"
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\wubi_settings.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${UNINST_KEY}" "URLInfoAbout" "https://github.com/BenjaminHernandez9794/wubi"
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1

  ; 自动更新：登录时启动 wubi_update.exe（常驻，每天检查一次；设置里可关）
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "WubiIMEUpdate" '"$INSTDIR\wubi_update.exe"'
  ; 现在就以普通用户身份启动（借 explorer 降权，不带参数即常驻模式）
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\wubi_update.exe"'
SectionEnd

Section "Uninstall"
  SetShellVarContext all
  ${If} ${RunningX64}
    SetRegView 64
    !insertmacro RegDll "x64" "$WINDIR\System32\${SUBDIR}\wubi_tsf.dll" "/u"
    !insertmacro RegDll "x86" "$WINDIR\SysWOW64\${SUBDIR}\wubi_tsf.dll" "/u"
    ${DisableX64FSRedirection}
    Delete /REBOOTOK "$WINDIR\System32\${SUBDIR}\wubi_tsf.dll"
    Delete /REBOOTOK "$WINDIR\System32\${SUBDIR}\wubi_tsf.dll.old*"
    RMDir /REBOOTOK "$WINDIR\System32\${SUBDIR}"
    ${EnableX64FSRedirection}
    Delete /REBOOTOK "$WINDIR\SysWOW64\${SUBDIR}\wubi_tsf.dll"
    Delete /REBOOTOK "$WINDIR\SysWOW64\${SUBDIR}\wubi_tsf.dll.old*"
    RMDir /REBOOTOK "$WINDIR\SysWOW64\${SUBDIR}"
  ${Else}
    !insertmacro RegDll "x86" "$SYSDIR\${SUBDIR}\wubi_tsf.dll" "/u"
    Delete /REBOOTOK "$SYSDIR\${SUBDIR}\wubi_tsf.dll"
    Delete /REBOOTOK "$SYSDIR\${SUBDIR}\wubi_tsf.dll.old*"
    RMDir /REBOOTOK "$SYSDIR\${SUBDIR}"
  ${EndIf}
  ; 旧布局残留
  Delete /REBOOTOK "$INSTDIR\x64\wubi_tsf.dll*"
  Delete /REBOOTOK "$INSTDIR\x86\wubi_tsf.dll*"
  RMDir /REBOOTOK "$INSTDIR\x64"
  RMDir /REBOOTOK "$INSTDIR\x86"
  DeleteRegValue HKLM "Software\WubiIME" "InstallDir"
  DeleteRegKey /ifempty HKLM "Software\WubiIME"
  RMDir /r "$INSTDIR\data"
  nsExec::Exec 'taskkill /F /IM wubi_update.exe'
  nsExec::Exec 'taskkill /F /IM wubi_settings.exe'
  DeleteRegValue HKLM "Software\Microsoft\Windows\CurrentVersion\Run" "WubiIMEUpdate"
  Delete "$INSTDIR\wubi_settings.exe"
  Delete "$INSTDIR\wubi_update.exe"
  Delete "$INSTDIR\uninstall.exe"
  RMDir /REBOOTOK "$INSTDIR"
  Delete "$SMPROGRAMS\${APPNAME} 设置.lnk"
  DeleteRegKey HKLM "${UNINST_KEY}"
  ; 在线词库（当前用户的 %LOCALAPPDATA%\WubiIME\dicts）可以重新下载，删掉；DictDir 清掉后重装会重新下载
  SetShellVarContext current
  RMDir /r /REBOOTOK "$LOCALAPPDATA\WubiIME\dicts"
  RMDir "$LOCALAPPDATA\WubiIME"
  DeleteRegValue HKCU "Software\WubiIME" "DictDir"
  DeleteRegValue HKCU "Software\WubiIME" "DictVersion"
  DeleteRegValue HKCU "Software\WubiIME" "DictLabel"
  DeleteRegValue HKCU "Software\WubiIME" "LastDictCheck"
  ; 用户词库（%APPDATA%\WubiIME）和设置（HKCU\Software\WubiIME）保留，重装后继续使用
SectionEnd
