@echo off
cd /d "%~dp0"
if exist "%~dp0GNome.exe" (
  start "" "%~dp0GNome.exe" %*
  exit /b 0
)
if not exist "Game\GNome.exe" (
  echo Run Setup.cmd first.
  pause
  exit /b 1
)
start "" "%~dp0Game\GNome.exe" %*
