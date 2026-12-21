@echo off
setlocal
cd /d "%~dp0"
if not exist compiler.exe (
    call build.bat
    if errorlevel 1 exit /b 1
)
if exist ".venv\Scripts\python.exe" (
    ".venv\Scripts\python.exe" -m gui.workbench
) else (
    python -m gui.workbench
)
if errorlevel 1 (
    echo See README.md for GUI installation instructions.
    exit /b 1
)
