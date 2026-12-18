@echo off
setlocal
rem Builds the Skyrim VR DLL. Needs Visual Studio 2022 (C++ workload), CMake, git and a full vcpkg clone (VCPKG_ROOT).
rem Optional: set COMMONLIB_SSE_FOLDER to an existing CommonLibSSE-NG v4.39.3 checkout.

set "ROOT_DIR=%~dp0"
if "%ROOT_DIR:~-1%"=="\" set "ROOT_DIR=%ROOT_DIR:~0,-1%"
set "BUILD_DIR=%ROOT_DIR%\build-vr"

if not defined VCPKG_ROOT (
    echo ERROR: set VCPKG_ROOT to your vcpkg folder first.
    exit /b 1
)
if not defined COMMONLIB_SSE_FOLDER set "COMMONLIB_SSE_FOLDER=%ROOT_DIR%\extern\CommonLibSSE-NG"
if not exist "%COMMONLIB_SSE_FOLDER%\CMakeLists.txt" (
    git clone --depth 1 --branch v4.39.3 --recurse-submodules --shallow-submodules https://github.com/alandtse/CommonLibVR "%COMMONLIB_SSE_FOLDER%" || exit /b 1
)

cmake -S "%ROOT_DIR%" -B "%BUILD_DIR%" -G "Visual Studio 17 2022" -A x64 ^
    -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" ^
    -DVCPKG_TARGET_TRIPLET=x64-windows-static ^
    -DFLUGGEGECHEIMEN_VR=ON ^
    -DCOMMONLIB_SSE_FOLDER="%COMMONLIB_SSE_FOLDER%" || exit /b 1
cmake --build "%BUILD_DIR%" --config Release --parallel || exit /b 1
"%BUILD_DIR%\Release\FluggegecheimenTests.exe" || exit /b 1

echo.
echo Done: "%BUILD_DIR%\Release\Fluggegecheimen.dll"
exit /b 0
