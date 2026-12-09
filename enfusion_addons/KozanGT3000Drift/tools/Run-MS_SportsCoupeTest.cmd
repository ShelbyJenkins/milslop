@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\addon\KozanGT3000Drift.gproj" -World "$KozanGT3000Drift:Worlds/Testing/MS_SportsCoupeTest/MS_SportsCoupeTest.ent" -Port 22143 -ReadyPattern "Starting RPL server" -HostOnly -NoSound
exit /b %ERRORLEVEL%
