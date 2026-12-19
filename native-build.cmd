@echo off
setlocal EnableExtensions

rem Auto-discover Visual Studio 2022 (BuildTools / Community / Professional / Enterprise)
set "VCVARS="
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
    for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
    )
)
if not defined VCVARS (
    for %%p in (
        "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
        "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
        "%ProgramFiles%\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat"
        "%ProgramFiles%\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
        "%ProgramFiles%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
    ) do (
        if not defined VCVARS if exist %%~p set "VCVARS=%%~p"
    )
)
if not defined VCVARS (
    echo [ERROR] Could not locate Visual Studio 2022 vcvars64.bat. Install MSVC x64 Build Tools.
    exit /b 1
)
call "%VCVARS%" >nul
if errorlevel 1 exit /b 1

rem Optional dependency path overrides (defaults match standard sibling layout)
if not defined VISE_SDK_INC set "VISE_SDK_INC=..\sdk\include"
if not defined SM64_SRC set "SM64_SRC=..\sm64\src"

if not exist build\obj mkdir build\obj

set "COPTS=/nologo /c /MP /std:c++20 /utf-8 /EHsc /O2 /MT /arch:AVX2 /GL /Isrc /I"%VISE_SDK_INC%" /I"%SM64_SRC%" /Fobuild\obj\"
set "LIBS=/nologo /LTCG /delayload:sm64.dll sm64.lib delayimp.lib user32.lib gdi32.lib winmm.lib winhttp.lib d3d12.lib d3dcompiler.lib bcrypt.lib dxgi.lib"

set "CORE_SRCS=src\core\config.cpp src\core\input.cpp src\core\log.cpp src\core\overlay.cpp src\core\updater.cpp"
set "AUDIO_SRCS=src\audio\audio_engine.cpp"
set "RIG_SRCS=src\rig\peach_rom.cpp src\rig\skeleton_rig.cpp src\rig\weapon_meshes.cpp"
set "SIM_SRCS=src\sim\sm64_sim.cpp"
set "RENDER_SRCS=src\render\d3d12_hook.cpp src\render\depth_probe.cpp src\render\exports.cpp src\render\gpu_pipeline.cpp src\render\scene_renderer.cpp"
set "GAME_SRCS=src\game\camera.cpp src\game\combat.cpp src\game\partner_duo.cpp src\game\ped_visual.cpp src\game\plugin.cpp src\game\rig_mode.cpp src\game\sm64_mode.cpp src\game\vehicle_mode.cpp src\game\voice_swap.cpp src\game\world_probe.cpp"

set "TEST_SRC="
if exist test-native.cpp set "TEST_SRC=test-native.cpp"

cl %COPTS% %CORE_SRCS% %AUDIO_SRCS% %RIG_SRCS% %SIM_SRCS% %RENDER_SRCS% %GAME_SRCS% %TEST_SRC%
if errorlevel 1 exit /b 1

set "SHARED_OBJS=build\obj\config.obj build\obj\input.obj build\obj\log.obj build\obj\overlay.obj build\obj\updater.obj build\obj\audio_engine.obj build\obj\peach_rom.obj build\obj\skeleton_rig.obj build\obj\weapon_meshes.obj build\obj\sm64_sim.obj build\obj\d3d12_hook.obj build\obj\depth_probe.obj build\obj\exports.obj build\obj\gpu_pipeline.obj build\obj\scene_renderer.obj"
set "GAME_OBJS=build\obj\camera.obj build\obj\combat.obj build\obj\partner_duo.obj build\obj\ped_visual.obj build\obj\plugin.obj build\obj\rig_mode.obj build\obj\sm64_mode.obj build\obj\vehicle_mode.obj build\obj\voice_swap.obj build\obj\world_probe.obj"

link /DLL /OUT:Vice64Native.asi %SHARED_OBJS% %GAME_OBJS% %LIBS%
if errorlevel 1 exit /b 1

if exist build\obj\test-native.obj (
    link /OUT:test-native.exe %SHARED_OBJS% build\obj\test-native.obj %LIBS%
    if errorlevel 1 exit /b 1
)
