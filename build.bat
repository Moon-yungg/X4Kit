@echo off
rem an MSVC environment that is already set up (developer prompt, CI) is used as is; otherwise the local Build Tools,
rem which also bring CMake and Ninja
where cl >nul 2>nul || call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d "%~dp0"
set PRESET=%1
if "%PRESET%"=="" set PRESET=release
cmake --preset %PRESET% || exit /b 1
cmake --build --preset %PRESET% || exit /b 1
ctest --preset %PRESET% -j 8 || exit /b 1
