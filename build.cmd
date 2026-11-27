@echo off
rem build.cmd - configure and build with the Visual Studio toolchain (x64; Ninja when it is installed, else NMake)
setlocal
set VSWHERE="%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`%VSWHERE% -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VSDIR=%%i
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build mkdir build
set GEN="NMake Makefiles"
where ninja >nul 2>nul && set GEN=Ninja
cmake -S . -B build -G %GEN% -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build build %* || exit /b 1
