@echo off
rem Builds Sens Lab on Windows. Needs CMake and Visual Studio 2022 (Desktop development with C++), plus git.
cmake -S . -B build
if errorlevel 1 goto fail
cmake --build build --config Release
if errorlevel 1 goto fail
echo.
echo Built: build\Release\senslab.exe
start "" build\Release\senslab.exe
goto :eof
:fail
echo Build failed. See README.md for requirements.
pause
