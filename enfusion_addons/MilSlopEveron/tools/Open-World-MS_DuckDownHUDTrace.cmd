@echo off
setlocal
call "%~dp0Open-World-MS_Everon.cmd" -EngineArgs "-scrDefine=MS_HUD_SLOT_TRACE" %*
exit /b %ERRORLEVEL%
