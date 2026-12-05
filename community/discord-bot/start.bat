@echo off
rem Double-click to start the Zero Drift bot. Keep the window open while it runs.
chcp 65001 >nul
cd /d "%~dp0"
set PY=
where py >nul 2>nul && set PY=py -3
if not defined PY where python >nul 2>nul && set PY=python
if not defined PY (
  echo Python isn't installed. Install it with:  winget install Python.Python.3.13
  pause
  exit /b 1
)
if not exist token.txt (
  echo Put your bot token in a file called token.txt in this folder, then run this again.
  pause
  exit /b 1
)
echo Checking discord.py...
%PY% -m pip install --disable-pip-version-check -q -r requirements.txt
%PY% bot.py
pause
