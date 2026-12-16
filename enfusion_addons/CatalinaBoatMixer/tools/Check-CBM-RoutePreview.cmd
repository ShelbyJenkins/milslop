@echo off
setlocal

for %%B in (HMAS_Adelaide Montique) do (
  "%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Run-CBM_Checks.ps1" -Boat %%B -Check route-preview
  if errorlevel 1 exit /b 1
)
exit /b 0
