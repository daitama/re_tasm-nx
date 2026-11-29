@echo off
rem tasm-nx: builds the host SDK (the code generator sdk\out\win-amd64\rexglue.exe that tools\codegen.ps1 runs).
rem The base's copy built "D:/Banjo kazooie port/out/host" (its author's tree); this one configures sdk\out\host in
rem this repository on first use, with tools\pc_env.bat's compilers.
rem Usage: tools\build_host.bat [target]   (default target: rexglue)
call "%~dp0pc_env.bat" || exit /b 1
set "HOST_DIR=%~dp0..\sdk\out\host"
set "TARGET=%1"
if "%TARGET%"=="" set "TARGET=rexglue"
if not exist "%HOST_DIR%\CMakeCache.txt" (
  cmake -S "%~dp0..\sdk" -B "%HOST_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release %REX_CMAKE_COMPILERS% -DREXGLUE_ENABLE_TRACY=OFF || exit /b 1
)
cmake --build "%HOST_DIR%" --target %TARGET% -j 10
