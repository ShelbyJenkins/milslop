@echo off
setlocal

"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\CatalinaBoatMixer\tools\Run-CBM_Checks.ps1" -Boat HMAS_Adelaide -Play -PlayUntilMeasured -PlayManeuver rough-sea -PlayClients 0 -Port 22124 %*
set "launcherExitCode=%ERRORLEVEL%"
exit /b %launcherExitCode%
