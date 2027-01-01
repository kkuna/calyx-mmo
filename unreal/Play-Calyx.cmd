@echo off
setlocal
cd /d "%~dp0"
set "PY=python.exe"
if exist "cache\python-path.txt" set /p PY=<"cache\python-path.txt"
if not exist "cache\local\Engine\Binaries\Win64\UnrealEditor.exe" (
    echo First run requires the Unreal development setup. See unreal\README.md.
    pause
    exit /b 1
)
echo Opening Emerald Reach. The game window closes with Esc.
"%PY%" "scripts\hunt.py" play --width 1920 --height 1080 %*
if errorlevel 1 pause
