@echo off
setlocal

call "%~dp0Run-MS_BurnIn.cmd" -Rotations 4
exit /b %ERRORLEVEL%
