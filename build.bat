@echo off
rem Double-click this file to build the trainer and put it into the game folder.
rem   build.bat clean   throws away the old build first
setlocal
title IceWare build
cd /d "%~dp0"

rem ---- Change this if the game is somewhere else. It is the folder with FarCry5.exe.
set "GAME=F:\UPLAY\Far Cry 5\bin"

set "TOOLS=%~dp0tools"
set "ZIP=%TOOLS%\compiler.zip"
set "URL=https://github.com/brechtsanders/winlibs_mingw/releases/download/14.2.0posix-19.1.7-12.0.0-msvcrt-r3/winlibs-x86_64-posix-seh-gcc-14.2.0-mingw-w64msvcrt-12.0.0-r3.zip"
set "HASH=ff475e985a98c5f3785129baf7460db14fee27708bce35f2833db5009507f1b9"

if /i "%~1"=="clean" if exist build\CMakeCache.txt (
    echo Removing the old build...
    rmdir /s /q build
)

if exist "%TOOLS%\ready.txt" goto build

rem ---------------------------------------------------------------- the compiler, only the first time
echo The compiler is not here yet. It is a free download of 236 MB from GitHub,
echo and needs about 900 MB in the "tools" folder. Nothing gets installed in Windows.
echo.
choice /c YN /m "Download it now"
if errorlevel 2 goto stop
if not exist "%TOOLS%" mkdir "%TOOLS%"
echo.
curl.exe -L --fail -o "%ZIP%" "%URL%"
if errorlevel 1 (
    echo.
    echo The download did not work. Check your internet connection and start this file again.
    goto failed
)
echo Checking the download...
certutil -hashfile "%ZIP%" SHA256 | findstr /i "%HASH%" >nul
if errorlevel 1 (
    echo The download is damaged or not the expected file. Start this file again.
    del "%ZIP%"
    goto failed
)
echo Unpacking, this takes a few minutes...
tar.exe -xf "%ZIP%" -C "%TOOLS%"
if errorlevel 1 (
    echo Unpacking did not work. Is there enough space on the disk?
    goto failed
)
del "%ZIP%"
echo ok> "%TOOLS%\ready.txt"

rem ---------------------------------------------------------------- building
:build
set "PATH=%TOOLS%\mingw64\bin;%PATH%"
echo.
echo Building...
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ >build.log 2>&1
if errorlevel 1 (
    type build.log
    echo.
    echo Preparing the build did not work. If you moved this folder, run "build.bat clean".
    goto failed
)
cmake --build build
if errorlevel 1 (
    echo.
    echo There is a mistake in the code. Look for the first line above that says "error".
    goto failed
)

if not exist bin mkdir bin
if not exist game-folder\FarCry5Trainer mkdir game-folder\FarCry5Trainer
copy /y build\FarCry5Trainer.dll bin\ >nul
if errorlevel 1 goto copyfailed
copy /y build\FarCry5Loader.exe bin\ >nul
if errorlevel 1 goto copyfailed
copy /y build\FarCry5Trainer.dll game-folder\FarCry5Trainer\ >nul
if errorlevel 1 goto copyfailed
copy /y build\winmm.dll game-folder\ >nul
if errorlevel 1 goto copyfailed

rem ---------------------------------------------------------------- into the game
if not exist "%GAME%\FC_m64.dll" (
    echo.
    echo Built, but the game is not in "%GAME%".
    echo Open build.bat with Notepad and change the path in the line with GAME at the top.
    goto failed
)
if not exist "%GAME%\FarCry5Trainer" mkdir "%GAME%\FarCry5Trainer"
:install
copy /y build\FarCry5Trainer.dll "%GAME%\FarCry5Trainer\" >nul 2>&1
if errorlevel 1 (
    echo.
    echo The game is still using the old version. Close Far Cry 5, then press a key to try again.
    pause >nul
    goto install
)
rem winmm.dll is left alone when it is missing, because it was then switched off on purpose.
if not exist "%GAME%\winmm.dll" (
    echo.
    echo Note: there is no winmm.dll in the game folder, so the game does not load the trainer.
    echo To switch it on, rename winmm.dll.off to winmm.dll, or copy it from "game-folder".
)
echo.
echo Done. The new version is in the game folder, so you can start Far Cry 5.
echo.
pause
exit /b 0

:copyfailed
echo.
echo Built, but a file in "bin" or "game-folder" could not be replaced. Is it open somewhere?
:failed
echo.
pause
exit /b 1

:stop
exit /b 1
