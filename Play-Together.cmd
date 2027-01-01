@echo off
rem Two local windows on one private world. The left window plays sound.
call "%~dp0unreal\Play-Calyx.cmd" --players 2 --width 960 --height 540 %*
