@echo off
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0Run-LiveCliSuite.ps1" -Package duct-mcp-enfusion -Features rmcp/server -TestTarget live_mcp
exit /b %ERRORLEVEL%
