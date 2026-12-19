@echo off
setlocal
cd /d "%~dp0"

where pwsh >nul 2>nul
if errorlevel 1 (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1"
) else (
    pwsh -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1"
)

if errorlevel 1 (
    echo.
    echo Build failed.
    pause
    exit /b 1
)

echo.
echo Build success.
if /i not "%~1"=="--no-pause" pause
exit /b 0
