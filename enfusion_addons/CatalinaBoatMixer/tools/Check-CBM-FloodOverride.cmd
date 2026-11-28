@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Run-CBM_Checks.ps1" -Boat Catalina_79 -Check flood-override
exit /b %errorlevel%
