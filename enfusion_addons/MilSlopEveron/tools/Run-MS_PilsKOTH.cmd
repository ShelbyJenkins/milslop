@echo off
setlocal
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\MilSlopCore\tools\Prepare-ArenaSnapshotCache.ps1" -WorldPath "%~dp0..\addon\Worlds\MS_Everon.ent" -IfMissing
if errorlevel 1 exit /b %ERRORLEVEL%
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\addon\MilSlopEveron.gproj" -World "$MilSlopEveron:Worlds/MS_Everon.ent" -Matchup "pils-dock-koth" -Port 22140 -ReadyPattern "MS_HOST event=started"
exit /b %ERRORLEVEL%
