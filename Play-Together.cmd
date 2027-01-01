@echo off
setlocal
rem Both players use their own slot on one PC. Only the first game plays audio.
set "client="
if exist "%~dp0unreal\cache\staged\Windows\Calyx\Binaries\Win64\Calyx-Win64-Shipping.exe" set "client=--staged"
echo Choose two different slots. Close the solo game before opening a shared world.
call "%~dp0unreal\Play-Calyx.cmd" --players 2 --two-windows --profiles %client% %*
