@echo off
rem Double-click to build and install Sens Lab. See setup.ps1 for what it does.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup.ps1"
if errorlevel 1 (
  echo.
  echo Setup stopped with an error. Read the message above, fix it, then run Setup.bat again.
)
echo.
pause
