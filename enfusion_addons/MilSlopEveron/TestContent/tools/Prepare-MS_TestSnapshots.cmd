@echo off
setlocal
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\..\MilSlopCore\tools\Prepare-ArenaSnapshotCache.ps1" -WorldPath "%~dp0..\Worlds\Testing\MS_ShipSpawns\MS_ShipSpawns.ent"
exit /b %ERRORLEVEL%
