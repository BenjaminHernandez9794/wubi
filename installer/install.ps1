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

Write-Host "安装到 $dst"
# 旧版本可能正被程序占用：先注销，再把占用的 DLL 改名
foreach ($arch in 'x64', 'x86') {
  $old = Join-Path $dst "$arch\wubi_tsf.dll"
  if (Test-Path $old) {
    $reg = if ($arch -eq 'x64') { "$env:SystemRoot\System32\regsvr32.exe" } else { "$env:SystemRoot\SysWOW64\regsvr32.exe" }
    & $reg /s /u $old | Out-Null
    try { Remove-Item $old -Force } catch { Rename-Item $old "wubi_tsf.dll.old.$(Get-Random)" }
  }
}

New-Item -ItemType Directory -Force -Path "$dst\x64", "$dst\data" | Out-Null
Copy-Item "$src\x64\wubi_tsf.dll" "$dst\x64\" -Force
Copy-Item "$src\data\*" "$dst\data\" -Force -Recurse
$has86 = Test-Path "$src\x86\wubi_tsf.dll"
if ($has86) {
  New-Item -ItemType Directory -Force -Path "$dst\x86" | Out-Null
  Copy-Item "$src\x86\wubi_tsf.dll" "$dst\x86\" -Force
}
Copy-Item "$src\uninstall.ps1" "$dst\" -Force
if (Test-Path "$src\wubi_settings.exe") { Copy-Item "$src\wubi_settings.exe" "$dst\" -Force }

# 64 位程序用 x64 DLL，32 位程序用 x86 DLL
Start-Process "$env:SystemRoot\System32\regsvr32.exe" -ArgumentList "/s `"$dst\x64\wubi_tsf.dll`"" -Wait
if ($has86 -and (Test-Path "$env:SystemRoot\SysWOW64")) {
  Start-Process "$env:SystemRoot\SysWOW64\regsvr32.exe" -ArgumentList "/s `"$dst\x86\wubi_tsf.dll`"" -Wait
}

Write-Host ""
Write-Host "安装完成。到 设置 > 时间和语言 > 语言和区域 > 中文(简体) > 语言选项 > 键盘 里确认已有“五笔拼音混输”，"
Write-Host "然后按 Win+空格 切换到它。打开的程序需要重新启动才会加载新版本。"
Read-Host "按回车键关闭"
