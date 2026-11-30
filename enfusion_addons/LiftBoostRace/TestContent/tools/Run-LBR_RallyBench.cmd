@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\tools\Run-Bench.ps1" -Project "%~dp0..\LiftBoostRaceTestContent.gproj" -World "$LiftBoostRaceTestContent:Worlds/Testing/LBR_RallyBench/LBR_RallyBench.ent" -Port 22148 -Tag LBR_RALLY_BENCH -FinishSeconds 240
set "launcherExitCode=%ERRORLEVEL%"
rem Keep the measurements on screen when started by a double click.
echo %CMDCMDLINE% | findstr /i /c:" /c " >nul && pause
exit /b %launcherExitCode%
