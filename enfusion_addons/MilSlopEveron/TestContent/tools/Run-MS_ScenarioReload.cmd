@echo off
setlocal

call "%~dp0Run-MS_BurnIn.cmd" -QuickCheck -ReloadScenario
exit /b %ERRORLEVEL%
