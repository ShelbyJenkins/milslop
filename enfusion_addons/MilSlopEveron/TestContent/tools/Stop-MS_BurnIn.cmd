@echo off
call "%~dp0Run-MS_BurnIn.cmd" -Stop %*
exit /b %ERRORLEVEL%
