@echo off
rem Double-click to build the Zero Drift server. Needs Python 3 (see HOW-TO.md).
chcp 65001 >nul
cd /d "%~dp0"
where py >nul 2>nul
if %errorlevel%==0 (
  py -3 build_server.py %*
) else (
  where python >nul 2>nul
  if errorlevel 1 (
    echo Python isn't installed. Install it with:  winget install Python.Python.3.12
    echo or from https://www.python.org/downloads/ ^(tick "Add python.exe to PATH"^), then run this again.
  ) else (
    python build_server.py %*
  )
)
echo.
pause
