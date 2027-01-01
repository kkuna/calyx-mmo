@echo off
setlocal
set "stage=%~dp0unreal\cache\staged\Windows"
if not exist "%stage%\Calyx.exe" (
    echo Calyx has not been packaged on this PC.
    echo Run unreal\scripts\package.ps1 in PowerShell, or open Play-Calyx.cmd for the development build.
    pause
    exit /b 1
)
start "Calyx" /d "%stage%" "%stage%\Calyx.exe" -CalyxProfiles -CalyxDebug -NoSplash -NoSendAnalytics -multihome=127.0.0.1
