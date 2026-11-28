@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\MilSlopTestContent.gproj" -World "$MilSlopTestContent:Worlds/Testing/MS_PartyBoat/MS_PartyBoat.ent" -Port 22139 -ReadyPattern "MS_PARTY_BOAT READY guests=7"
exit /b %ERRORLEVEL%
