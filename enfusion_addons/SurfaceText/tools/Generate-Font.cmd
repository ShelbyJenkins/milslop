@echo off
setlocal
python "%~dp0Generate-Font.py"
exit /b %ERRORLEVEL%
