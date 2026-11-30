@echo off
setlocal

rem One deliberate client freeze, with the server still moving; judges the full deck and recovery.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\CatalinaBoatMixer\tools\Run-CBM_Checks.ps1" -Boat HMAS_Adelaide -Play -PlayUntilMeasured -PlayClientFreeze -Port 22121 %*
set "launcherExitCode=%ERRORLEVEL%"
exit /b %launcherExitCode%
