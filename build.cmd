@echo off
setlocal
cd /d "%~dp0"
python -B tools\build.py
exit /b %errorlevel%
