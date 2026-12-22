@echo off
setlocal

"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Run-VehicleCorrections.ps1" -ServerHost linux-test
exit /b %ERRORLEVEL%
