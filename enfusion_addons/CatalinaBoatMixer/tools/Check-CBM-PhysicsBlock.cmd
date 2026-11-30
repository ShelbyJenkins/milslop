@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Run-CBM_Checks.ps1" -Boat HMAS_Adelaide -Check physics-block -Port 22669 -TimeoutSeconds 360
exit /b %errorlevel%
