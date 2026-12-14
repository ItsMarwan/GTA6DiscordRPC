@echo off
setlocal
cd /d "%~dp0"
if not exist build mkdir build
cmake -S . -B build -A x64
if errorlevel 1 goto :failed
cmake --build build --config Release
if errorlevel 1 goto :failed
echo.
echo Build complete. GTA6DiscordRPC.asi is in build\Release\
exit /b 0
:failed
echo.
echo Build failed. Check the error output above.
exit /b 1
