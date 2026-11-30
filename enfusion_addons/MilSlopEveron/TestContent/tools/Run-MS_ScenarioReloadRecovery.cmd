@echo off
setlocal
call "%~dp0Run-MS_BurnIn.cmd" -QuickCheck -ReloadScenario -ReloadRecovery -Bots 3 -Rotations 2
exit /b %ERRORLEVEL%
