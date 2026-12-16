@echo off
setlocal
cd /d "%~dp0"
if not defined MSYS2_ROOT set "MSYS2_ROOT=C:\msys64"
if /i "%~1"=="android" goto android
if not exist "%MSYS2_ROOT%\usr\bin\make.exe" (
    echo Install MSYS2 with make and mingw-w64-ucrt-x86_64-gcc. See DEVELOPMENT.md.
    exit /b 1
)
set "PATH=%MSYS2_ROOT%\ucrt64\bin;%MSYS2_ROOT%\usr\bin;%PATH%"
set "MSYSTEM=UCRT64"
"%MSYS2_ROOT%\usr\bin\make.exe" -j2 CROSS= all test windows-test
if errorlevel 1 exit /b 1
echo Windows: %CD%\out\WirelessTray.exe
if /i "%~1"=="windows" exit /b 0
:android
where gradle >nul 2>&1
if errorlevel 1 (
    echo Install Gradle 8.9 and JDK 17, then set ANDROID_HOME. See DEVELOPMENT.md.
    exit /b 1
)
call gradle -p android :app:assembleDebug
if errorlevel 1 exit /b 1
echo Android: %CD%\android\app\build\outputs\apk\debug\app-debug.apk
