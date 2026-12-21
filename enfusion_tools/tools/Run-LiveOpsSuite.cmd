@echo off
setlocal
set "runner=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
set "suite=-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Run-LiveCliSuite.ps1" -Package duct-ops-enfusion -Features cli -TestTarget live_cli"
"%runner%" %suite% -Skip game_client_roles
if errorlevel 1 exit /b %ERRORLEVEL%
"%runner%" %suite% -Filter game_client_roles -NonInteractiveStation
exit /b %ERRORLEVEL%
