@echo off
cd /d "%~dp0"
where py >nul 2>nul
if %errorlevel%==0 (
    py -3 monitor\server.py --open
) else (
    python monitor\server.py --open
)
if errorlevel 1 pause
