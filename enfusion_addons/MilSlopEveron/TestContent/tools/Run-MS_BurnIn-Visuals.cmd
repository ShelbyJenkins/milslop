@echo off
setlocal

call "%~dp0Run-MS_BurnIn.cmd" -Visuals
exit /b %ERRORLEVEL%
