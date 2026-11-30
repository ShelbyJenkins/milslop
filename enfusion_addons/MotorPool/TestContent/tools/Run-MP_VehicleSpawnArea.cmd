@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\..\tools\Run-EnfusionListenSession.ps1" -Project "%~dp0..\MotorPoolTestContent.gproj" -World "$MotorPoolTestContent:Worlds/Testing/MP_VehicleSpawnArea/MP_VehicleSpawnArea.ent" -Port 22129 -ReadyPattern "MOTORPOOL_PADSPAWN event=ready" -MotorPoolValidation area
exit /b %ERRORLEVEL%
