@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Publish-Website.ps1" -ServersOnly
if errorlevel 1 (
    pause
    exit /b 1
)
