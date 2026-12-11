@echo off
setlocal
pushd "%~dp0.." || exit /b 1
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "& '..\..\tools\Open-EnfusionWorld.ps1' -WorldPath 'Worlds\Testing\MS_S105SingleX\MS_S105SingleX.ent' -EngineArgs @('-noSound','-plugin=MS_S105DoorKeyPlay','-msS105PhysicalX')"
set "testResult=%ERRORLEVEL%"
popd
exit /b %testResult%
