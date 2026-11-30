@echo off
setlocal
call "%~dp0..\..\tools\Prepare-MS_EveronSnapshots.cmd"
if errorlevel 1 exit /b %ERRORLEVEL%
call "%~dp0Prepare-MS_TestSnapshots.cmd"
if errorlevel 1 exit /b %ERRORLEVEL%
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\..\MilSlopCore\tools\Build-SnapshotProject.ps1" -ProjectPath "%~dp0..\MilSlopTestContent.gproj"
exit /b %ERRORLEVEL%
