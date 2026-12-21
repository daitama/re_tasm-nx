@echo off
setlocal
rem tasm-nx (2026-12-21, the web installer; the user: keep both NROs): the public NRO without the game's shaders. Its
rem shaders come from deko3d_glsl.bin, which tasm-nx-installer makes from the player's disc; the 126 DLC shaders stay
rem in it (tools\tasm_shader_records.py "nro_shaders"). Run first:
rem   py -3.14 tools\tasm_shader_records.py ... --out out\tasm_shader_records.json
rem   py -3.14 tools\renut_release_shaders.py --keep out\tasm_shader_records.json
rem Output: app\out\switch-installer\renut.nro (a folder of its own: the NRO with the shaders stays in switch-release)
if not exist "%~dp0..\app\out\renut_switch_release\shader_cache_switch.cpp" (
  echo build_switch_installer: run tools\renut_release_shaders.py --keep out\tasm_shader_records.json first
  exit /b 1
)
set "BUILD_DIR=%~dp0..\app\out\switch-installer"
set "RELEASE_SHADERS=ON"
call "%~dp0build_switch_release.bat" %*
