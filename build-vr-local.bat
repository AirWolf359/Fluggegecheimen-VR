@echo off
setlocal
rem Same as build-vr.bat, for Visual Studio 18 Build Tools with their bundled CMake, Ninja and vcpkg.
set "VS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "ROOT=%~dp0"
set "ROOT=%ROOT:~0,-1%"
cmake -S "%ROOT%" -B "%ROOT%\build-vr" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_TOOLCHAIN_FILE="%VS%\VC\vcpkg\scripts\buildsystems\vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows-static ^
  -DFLUGGEGECHEIMEN_VR=ON -DCOMMONLIB_SSE_FOLDER="%ROOT%\extern\CommonLibSSE-NG" || exit /b 1
cmake --build "%ROOT%\build-vr" || exit /b 1
"%ROOT%\build-vr\FluggegecheimenTests.exe" || exit /b 1
