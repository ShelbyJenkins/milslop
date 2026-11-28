@echo off
setlocal

rem Standalone ocean deck test. Ends when the client records the Workbench-authored observation window, then judges both machines.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\CatalinaBoatMixer\tools\Run-CBM_Checks.ps1" -Boat HMAS_Adelaide -Play -PlayUntilMeasured -Port 22120 %*
set "launcherExitCode=%ERRORLEVEL%"
exit /b %launcherExitCode%
