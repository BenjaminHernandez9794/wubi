# 五笔拼音混输 卸载脚本（需要管理员权限）
$dst = Join-Path $env:ProgramFiles 'WubiIME'
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
  Start-Process powershell -Verb RunAs -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$($MyInvocation.MyCommand.Path)`""
  exit
}
$sys64 = Join-Path $env:SystemRoot 'System32\IME\WubiIME'
$sys32 = Join-Path $env:SystemRoot 'SysWOW64\IME\WubiIME'
foreach ($p in @("$sys64\wubi_tsf.dll", "$dst\x64\wubi_tsf.dll")) {
  if (Test-Path $p) { Start-Process "$env:SystemRoot\System32\regsvr32.exe" -ArgumentList "/s /u `"$p`"" -Wait }
}
foreach ($p in @("$sys32\wubi_tsf.dll", "$dst\x86\wubi_tsf.dll")) {
  if (Test-Path $p) { Start-Process "$env:SystemRoot\SysWOW64\regsvr32.exe" -ArgumentList "/s /u `"$p`"" -Wait }
}
foreach ($d in $sys64, $sys32) {
  if (Test-Path $d) { try { Remove-Item $d -Recurse -Force -ErrorAction Stop } catch { Write-Host "$d 正被占用，重启后可手动删除" } }
}
Remove-ItemProperty -Path 'HKLM:\Software\WubiIME' -Name InstallDir -ErrorAction SilentlyContinue
Set-Location $env:TEMP
try {
  Remove-Item $dst -Recurse -Force -ErrorAction Stop
  Write-Host "已卸载。"
} catch {
  Write-Host "已注销输入法。部分文件正被程序占用，重启后可手动删除 $dst"
}
Read-Host "按回车键关闭"
