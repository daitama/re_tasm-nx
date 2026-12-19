@echo off
rem tasm-nx: builds the host SDK (the code generator sdk\out\host\out\rexglue.exe that tools\codegen.ps1 runs on a fresh clone).
rem The base's copy built "D:/Banjo kazooie port/out/host" (its author's tree); this one configures sdk\out\host in
rem this repository on first use, with tools\pc_env.bat's compilers.
rem Usage: tools\build_host.bat [target]   (default target: rexglue)
call "%~dp0pc_env.bat" || exit /b 1
set "HOST_DIR=%~dp0..\sdk\out\host"
rem tasm-nx (2026-12-19, the clean-clone test): the host build keeps its libraries and rexglue.exe in sdk\out\host\out
rem (REXGLUE_OUTPUT_IN_BUILD). In sdk\out\win-amd64 its rexruntime (no Vulkan) replaced the PC build's, and the PC
rem build's rexgpu-xenos.dll then failed to link. tools\codegen.ps1 takes this rexglue.exe when the PC build has none.
set "TARGET=%1"
if "%TARGET%"=="" set "TARGET=rexglue"
if not exist "%HOST_DIR%\CMakeCache.txt" (
  cmake -S "%~dp0..\sdk" -B "%HOST_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release %REX_CMAKE_COMPILERS% -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_OUTPUT_IN_BUILD=ON || exit /b 1
)
cmake --build "%HOST_DIR%" --target %TARGET% -j 10
