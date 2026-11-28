@echo off
setlocal
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\MilSlopCore\tools\Prepare-ArenaSnapshotCache.ps1" -WorldPath "%~dp0..\Worlds\MS_Everon.ent"
exit /b %ERRORLEVEL%
