@echo off
setlocal

rem Helicopter, bot, loaded-deck, jeep and car checks run concurrently on five ships in one server/client session.
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0..\..\CatalinaBoatMixer\tools\Run-CBM_Checks.ps1" -Boat HMAS_Adelaide -Check deck-helicopters -PlayClients 2 -Port 22126 %*
set "launcherExitCode=%ERRORLEVEL%"
exit /b %launcherExitCode%
