# 五笔拼音混输 卸载脚本（需要管理员权限）
$dst = Join-Path $env:ProgramFiles 'WubiIME'
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) {
  Start-Process powershell -Verb RunAs -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$($MyInvocation.MyCommand.Path)`""
  exit
}
if (Test-Path "$dst\x64\wubi_tsf.dll") {
  Start-Process "$env:SystemRoot\System32\regsvr32.exe" -ArgumentList "/s /u `"$dst\x64\wubi_tsf.dll`"" -Wait
}
if (Test-Path "$dst\x86\wubi_tsf.dll") {
  Start-Process "$env:SystemRoot\SysWOW64\regsvr32.exe" -ArgumentList "/s /u `"$dst\x86\wubi_tsf.dll`"" -Wait
}
Set-Location $env:TEMP
try {
  Remove-Item $dst -Recurse -Force -ErrorAction Stop
  Write-Host "已卸载。"
} catch {
  Write-Host "已注销输入法。部分文件正被程序占用，重启后可手动删除 $dst"
}
Read-Host "按回车键关闭"
