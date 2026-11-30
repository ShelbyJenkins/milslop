@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\..\LiftBoostRace\tools\Run-Bench.ps1" -Project "%~dp0..\KozanGT3000DriftTestContent.gproj" -World "$KozanGT3000DriftTestContent:Worlds/Testing/MS_SportsCoupeDriftBench/MS_SportsCoupeDriftBench.ent" -Port 22147
set "launcherExitCode=%ERRORLEVEL%"
rem Keep the scorecard on screen when started by a double click.
echo %CMDCMDLINE% | findstr /i /c:" /c " >nul && pause
exit /b %launcherExitCode%
