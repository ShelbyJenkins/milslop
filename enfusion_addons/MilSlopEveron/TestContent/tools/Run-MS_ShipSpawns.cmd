@echo off
setlocal
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\..\MilSlopCore\tools\Prepare-ArenaSnapshotCache.ps1" -WorldPath "%~dp0..\Worlds\Testing\MS_ShipSpawns\MS_ShipSpawns.ent" -IfMissing
if errorlevel 1 exit /b %ERRORLEVEL%
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\MilSlopTestContent.gproj" -World "$MilSlopTestContent:Worlds/Testing/MS_ShipSpawns/MS_ShipSpawns.ent" -Port 22138 -ReadyPattern "MS_HOST event=started"
exit /b %ERRORLEVEL%
