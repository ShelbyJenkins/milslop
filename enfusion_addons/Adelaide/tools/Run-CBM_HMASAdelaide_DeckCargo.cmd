@echo off
setlocal

rem Existing Demo Deck world, dynamic cargo container, deck velocity matching.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\CatalinaBoatMixer\tools\Run-CBM_Checks.ps1" -Boat HMAS_Adelaide -Check spring-scale -SpringScenario cargo -SpringSupport rigid -SpringFleet -DeckVelocityMatch 0.6 -LocalPilot -ShowClient -Port 22110 -TimeoutSeconds 240 %*
set "launcherExitCode=%ERRORLEVEL%"
exit /b %launcherExitCode%
