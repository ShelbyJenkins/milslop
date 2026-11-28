@echo off
setlocal

call "%~dp0Run-MS_BurnIn.cmd" -QuickCheck -Rotations 1
exit /b %ERRORLEVEL%
