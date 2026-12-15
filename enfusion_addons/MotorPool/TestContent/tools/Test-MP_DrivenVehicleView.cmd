@echo off
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Test-MP_DrivenVehicleView.ps1"
exit /b %ERRORLEVEL%
