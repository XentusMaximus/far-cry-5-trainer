@echo off
rem Drop a .blend file on this. It saves the model in it as a GLB file for IceWare.
setlocal
title Export for IceWare
if "%~1"=="" (
    echo Drop a .blend file on this file with the mouse.
    goto end
)
if /i not "%~x1"==".blend" (
    echo This is not a .blend file: "%~1"
    goto end
)
set "BLENDER="
for /f "delims=" %%d in ('dir /b /ad /on "%ProgramFiles%\Blender Foundation" 2^>nul') do if exist "%ProgramFiles%\Blender Foundation\%%d\blender.exe" set "BLENDER=%ProgramFiles%\Blender Foundation\%%d\blender.exe"
if not defined BLENDER if exist "%ProgramFiles(x86)%\Steam\steamapps\common\Blender\blender.exe" set "BLENDER=%ProgramFiles(x86)%\Steam\steamapps\common\Blender\blender.exe"
if not defined BLENDER for /f "delims=" %%b in ('where blender.exe 2^>nul') do if not defined BLENDER set "BLENDER=%%b"
if not defined BLENDER (
    echo Blender was not found. Install it from https://www.blender.org, or open the
    echo .blend file in Blender and run export_for_iceware.py there.
    goto end
)
echo Working on "%~nx1". This can take a minute...
"%BLENDER%" --background "%~1" --python "%~dp0export_for_iceware.py" -- --iceware "%~1" > "%TEMP%\iceware-export.txt" 2>&1
find "IceWare: " < "%TEMP%\iceware-export.txt"
find "IceWare: DONE" < "%TEMP%\iceware-export.txt" >nul
if errorlevel 1 (
    echo.
    echo It did not work. Send this file to whoever helps you: "%TEMP%\iceware-export.txt"
)
:end
echo.
pause
