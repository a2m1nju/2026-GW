@echo off
setlocal
cd /d "%~dp0SimpleGame"
if not exist "..\Debug\SimpleGame.exe" (
  echo Build the project first using build_nereid.cmd.
  pause
  exit /b 1
)
"..\Debug\SimpleGame.exe"
