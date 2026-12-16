# 五笔拼音混输 安装脚本（需要管理员权限）
# 目录布局：<本脚本目录>\x64\wubi_tsf.dll、x86\wubi_tsf.dll、data\*.bin
$ErrorActionPreference = 'Stop'
$src = Split-Path -Parent $MyInvocation.MyCommand.Path
$dst = Join-Path $env:ProgramFiles 'WubiIME'

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
  Start-Process powershell -Verb RunAs -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$($MyInvocation.MyCommand.Path)`""
  exit
}

Write-Host "安装到 $dst（输入法 DLL 装到 System32\IME\WubiIME）"
# v0.5.1 起 DLL 放系统目录（CS2 等开 Trusted Mode 的游戏只加载系统目录里的输入法）
$sys64 = Join-Path $env:SystemRoot 'System32\IME\WubiIME'
$sys32 = Join-Path $env:SystemRoot 'SysWOW64\IME\WubiIME'
$has86 = (Test-Path "$src\x86\wubi_tsf.dll") -and (Test-Path "$env:SystemRoot\SysWOW64")

function Drop-Dll($path) {
  if (Test-Path $path) {
    try { Remove-Item $path -Force } catch { Rename-Item $path "wubi_tsf.dll.old.$(Get-Random)" }
  }
}
# 旧布局（0.5.0 及以前）：Program Files\WubiIME\x64|x86
foreach ($arch in 'x64', 'x86') { Drop-Dll (Join-Path $dst "$arch\wubi_tsf.dll") }

New-Item -ItemType Directory -Force -Path $sys64, "$dst\data" | Out-Null
Drop-Dll "$sys64\wubi_tsf.dll"
Copy-Item "$src\x64\wubi_tsf.dll" "$sys64\" -Force
if ($has86) {
  New-Item -ItemType Directory -Force -Path $sys32 | Out-Null
  Drop-Dll "$sys32\wubi_tsf.dll"
  Copy-Item "$src\x86\wubi_tsf.dll" "$sys32\" -Force
}
Copy-Item "$src\data\*" "$dst\data\" -Force -Recurse
Copy-Item "$src\uninstall.ps1" "$dst\" -Force
if (Test-Path "$src\wubi_settings.exe") { Copy-Item "$src\wubi_settings.exe" "$dst\" -Force }
if (Test-Path "$src\wubi_update.exe") { Copy-Item "$src\wubi_update.exe" "$dst\" -Force }
& icacls "$dst" /grant '*S-1-15-2-1:(OI)(CI)RX' /T /Q | Out-Null

# DLL 通过这个值找到词库和设置程序
New-Item -Path 'HKLM:\Software\WubiIME' -Force | Out-Null
Set-ItemProperty -Path 'HKLM:\Software\WubiIME' -Name InstallDir -Value $dst

# 64 位程序用 x64 DLL，32 位程序用 x86 DLL
Start-Process "$env:SystemRoot\System32\regsvr32.exe" -ArgumentList "/s `"$sys64\wubi_tsf.dll`"" -Wait
if ($has86) {
  Start-Process "$env:SystemRoot\SysWOW64\regsvr32.exe" -ArgumentList "/s `"$sys32\wubi_tsf.dll`"" -Wait
}

Write-Host ""
Write-Host "安装完成。到 设置 > 时间和语言 > 语言和区域 > 中文(简体) > 语言选项 > 键盘 里确认已有“五笔拼音混输”，"
Write-Host "然后按 Win+空格 切换到它。打开的程序需要重新启动才会加载新版本。"
Read-Host "按回车键关闭"
