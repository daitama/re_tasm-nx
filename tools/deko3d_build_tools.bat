@echo off
rem tasm-nx (2026-12-19, the clean-clone test): tools/deko3d_build_tools.sh for Windows' cmd. The MSYS2 cmake there
rem fails with the Visual Studio Ninja (its /d/ paths), so this one takes Visual Studio's CMake and Ninja with
rem devkitPro's MSYS2 clang, as out/deko3d_tools was built here.
rem   tools\deko3d_build_tools.bat <SPIRV-Cross source>   (a checkout of github.com/KhronosGroup/SPIRV-Cross)
setlocal
if "%~1"=="" (echo usage: tools\deko3d_build_tools.bat ^<SPIRV-Cross source^> & exit /b 1)
set "VSROOT=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools"
set "PATH=C:\devkitPro\msys2\clang64\bin;%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "ROOT=%~dp0.."
set "OUT=%ROOT%\out\deko3d_tools"
set "CC_ARGS=-DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=C:/devkitPro/msys2/clang64/bin/clang.exe -DCMAKE_CXX_COMPILER=C:/devkitPro/msys2/clang64/bin/clang++.exe -DCMAKE_EXE_LINKER_FLAGS=-static"
cmake -S "%~1" -B "%OUT%\spirv-cross-build" -G Ninja %CC_ARGS% -DSPIRV_CROSS_ENABLE_TESTS=OFF -DSPIRV_CROSS_SHARED=OFF -DSPIRV_CROSS_ENABLE_C_API=OFF || exit /b 1
ninja -C "%OUT%\spirv-cross-build" spirv-cross || exit /b 1
cmake -S "%ROOT%\app\thirdparty\uam" -B "%OUT%\uam-build" -G Ninja %CC_ARGS% || exit /b 1
ninja -C "%OUT%\uam-build" uam_tool || exit /b 1
"%OUT%\uam-build\uam.exe" --version
