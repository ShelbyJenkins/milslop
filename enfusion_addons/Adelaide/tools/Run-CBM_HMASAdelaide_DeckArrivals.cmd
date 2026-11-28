@echo off
setlocal

rem A player moved onto the moving deck by Game Master and the debug camera, and bots spawned there, one server and one client.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\CatalinaBoatMixer\tools\Run-CBM_Checks.ps1" -Boat HMAS_Adelaide -Check deck-arrivals -Port 22128 %*
set "launcherExitCode=%ERRORLEVEL%"
exit /b %launcherExitCode%
