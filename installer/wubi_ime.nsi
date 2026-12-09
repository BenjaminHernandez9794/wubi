; 五笔拼音混输 安装程序（NSIS 3，Unicode）
; 用法：makensis -DVERSION=0.3.0 -DSRC=<打包目录> -DOUT=<输出 exe> installer/wubi_ime.nsi
; 打包目录布局：x64\wubi_tsf.dll  x86\wubi_tsf.dll  data\*  wubi_settings.exe  wubi_update.exe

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

; 64 位系统：$WINDIR\Sysnative 是 64 位 regsvr32（安装程序本身是 32 位）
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

; 正被程序占用的 DLL 不能覆盖：先改名，重启后删除
!macro ReplaceDll ARCH
  ${If} ${FileExists} "$INSTDIR\${ARCH}\wubi_tsf.dll"
    ClearErrors
    Delete "$INSTDIR\${ARCH}\wubi_tsf.dll"
    ${If} ${Errors}
      System::Call 'kernel32::GetTickCount() i .r0'
      Rename "$INSTDIR\${ARCH}\wubi_tsf.dll" "$INSTDIR\${ARCH}\wubi_tsf.dll.old$0"
      Delete /REBOOTOK "$INSTDIR\${ARCH}\wubi_tsf.dll.old$0"
    ${EndIf}
  ${EndIf}
  SetOutPath "$INSTDIR\${ARCH}"
  File "${SRC}\${ARCH}\wubi_tsf.dll"
!macroend

Section "安装"
  SetShellVarContext all
  ${If} ${RunningX64}
    SetRegView 64
  ${EndIf}

  ; 清理以前留下的旧 DLL
  Delete "$INSTDIR\x64\wubi_tsf.dll.old*"
  Delete "$INSTDIR\x86\wubi_tsf.dll.old*"

  ${If} ${RunningX64}
    !insertmacro ReplaceDll "x64"
  ${EndIf}
  !insertmacro ReplaceDll "x86"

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

  ${If} ${RunningX64}
    !insertmacro RegDll "x64" "$INSTDIR\x64\wubi_tsf.dll" ""
  ${EndIf}
  !insertmacro RegDll "x86" "$INSTDIR\x86\wubi_tsf.dll" ""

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
    !insertmacro RegDll "x64" "$INSTDIR\x64\wubi_tsf.dll" "/u"
  ${EndIf}
  !insertmacro RegDll "x86" "$INSTDIR\x86\wubi_tsf.dll" "/u"

  Delete /REBOOTOK "$INSTDIR\x64\wubi_tsf.dll"
  Delete /REBOOTOK "$INSTDIR\x86\wubi_tsf.dll"
  Delete /REBOOTOK "$INSTDIR\x64\wubi_tsf.dll.old*"
  Delete /REBOOTOK "$INSTDIR\x86\wubi_tsf.dll.old*"
  RMDir /REBOOTOK "$INSTDIR\x64"
  RMDir /REBOOTOK "$INSTDIR\x86"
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
  ; 用户词库（%APPDATA%\WubiIME）和设置（HKCU\Software\WubiIME）保留，重装后继续使用
SectionEnd
