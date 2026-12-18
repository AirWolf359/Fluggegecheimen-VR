@echo off
setlocal enabledelayedexpansion

set "ROOT_DIR=%~dp0"
if "%ROOT_DIR:~-1%"=="\" set "ROOT_DIR=%ROOT_DIR:~0,-1%"
set "BUILD_DIR=%ROOT_DIR%\build"
set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"

if not defined VCPKG_ROOT set "VCPKG_ROOT=D:\vcpkg"
set "TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake"

where cmake >nul 2>&1
if errorlevel 1 (
    echo [Fluggegecheimen] ERROR: cmake was not found on PATH.
    exit /b 1
)

cmake -S "%ROOT_DIR%" -B "%BUILD_DIR%" ^
    -G "Visual Studio 17 2022" ^
    -A x64 ^
    -T version=14.44 ^
    -DCMAKE_TOOLCHAIN_FILE="%TOOLCHAIN_FILE%" ^
    -DVCPKG_TARGET_TRIPLET=x64-windows-static

if errorlevel 1 (
    echo [Fluggegecheimen] ERROR: CMake configure failed.
    exit /b 1
)

cmake --build "%BUILD_DIR%" --config "%CONFIG%" --parallel
if errorlevel 1 (
    echo [Fluggegecheimen] ERROR: Build failed.
    exit /b 1
)

set "TEST_EXE=%BUILD_DIR%\%CONFIG%\FluggegecheimenTests.exe"
if exist "%TEST_EXE%" (
    echo [Fluggegecheimen] Running unit tests...
    "%TEST_EXE%"
    if errorlevel 1 (
        echo [Fluggegecheimen] ERROR: Unit tests failed!
        exit /b 1
    )
)

echo [Fluggegecheimen] Build and tests succeeded (%CONFIG%).
exit /b 0
