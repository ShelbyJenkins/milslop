@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Invoke-RVValidation.ps1" -World RV_CurtainSmokeIntegrationValidation
exit /b %ERRORLEVEL%
