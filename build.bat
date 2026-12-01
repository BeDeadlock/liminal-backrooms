@echo off
setlocal enabledelayedexpansion
REM ============================================================
REM  LIMINAL BACKROOMS  -  one click build (MSVC x64)
REM
REM  Does NOT require a "Developer Command Prompt":
REM  it locates the MSVC toolset and the Windows SDK by itself,
REM  sets INCLUDE / LIB / PATH, then calls cl.exe.
REM
REM  Usage: double click build.bat, or run  build.bat  in cmd
REM ============================================================

set "ROOT=%~dp0"
cd /d "%ROOT%"

echo [1/4] Locating Visual Studio C++ toolset ...

REM ---- Visual Studio installation path (vswhere, no registry access needed) ----
set "VSPATH="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" set "VSWHERE=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"

if exist "%VSWHERE%" (
  "%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%TEMP%\lb_vs.txt" 2>nul
  if exist "%TEMP%\lb_vs.txt" set /p VSPATH=<"%TEMP%\lb_vs.txt"
  del "%TEMP%\lb_vs.txt" >nul 2>nul
)

if not defined VSPATH goto :try_known_paths
if exist "%VSPATH%\VC\Tools\MSVC" goto :have_vs

:try_known_paths
for %%P in (
  "%ProgramFiles%\Microsoft Visual Studio\2022\Community"
  "%ProgramFiles%\Microsoft Visual Studio\2022\Professional"
  "%ProgramFiles%\Microsoft Visual Studio\2022\Enterprise"
  "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Community"
  "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Professional"
  "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\Enterprise"
  "D:\Visual Studio\Visual Studio 2022\Community"
  "D:\Visual Studio\Visual Studio 2022\Professional"
  "D:\Visual Studio\Visual Studio 2022\Enterprise"
) do (
  if not defined VSPATH if exist "%%~P\VC\Tools\MSVC" set "VSPATH=%%~P"
)

:have_vs
if not defined VSPATH (
  echo [ERROR] Visual Studio 2022 with "Desktop development with C++" was not found.
  echo         Install it, then run this script again.
  pause
  exit /b 1
)

REM ---- newest MSVC toolset under VC\Tools\MSVC ----
set "MSVCVER="
for /f "delims=" %%d in ('dir /b /ad /o-n "%VSPATH%\VC\Tools\MSVC" 2^>nul') do if not defined MSVCVER set "MSVCVER=%%d"
if not defined MSVCVER (
  echo [ERROR] No MSVC toolset found under "%VSPATH%\VC\Tools\MSVC".
  pause
  exit /b 1
)
set "MSVC=%VSPATH%\VC\Tools\MSVC\%MSVCVER%"

echo       VS      : %VSPATH%
echo       MSVC    : %MSVCVER%

REM ---- Windows 10/11 SDK ----
echo [2/4] Locating Windows SDK ...
set "SDKROOT="
for %%R in (
  "%ProgramFiles(x86)%\Windows Kits\10"
  "%ProgramFiles%\Windows Kits\10"
  "D:\Windows Kits\10"
  "C:\Windows Kits\10"
) do (
  if not defined SDKROOT if exist "%%~R\Include" set "SDKROOT=%%~R"
)

if not defined SDKROOT (
  echo [ERROR] Windows SDK not found. Install "Windows 10/11 SDK" from the VS installer.
  pause
  exit /b 1
)

set "SDKVER="
for /f "delims=" %%d in ('dir /b /ad /o-n "%SDKROOT%\Include" 2^>nul') do if not defined SDKVER set "SDKVER=%%d"
if not defined SDKVER (
  echo [ERROR] No SDK version found under "%SDKROOT%\Include".
  pause
  exit /b 1
)

echo       SDK     : %SDKROOT%\%SDKVER%

REM ---- build environment ----
set "PATH=%MSVC%\bin\Hostx64\x64;%SDKROOT%\bin\%SDKVER%\x64;%PATH%"
set "INCLUDE=%MSVC%\include;%SDKROOT%\Include\%SDKVER%\ucrt;%SDKROOT%\Include\%SDKVER%\um;%SDKROOT%\Include\%SDKVER%\shared;%SDKROOT%\Include\%SDKVER%\winrt"
set "LIB=%MSVC%\lib\x64;%SDKROOT%\Lib\%SDKVER%\ucrt\x64;%SDKROOT%\Lib\%SDKVER%\um\x64"

if not exist "%ROOT%build" mkdir "%ROOT%build"

echo [3/4] Compiling ...
cl /nologo /std:c++17 /EHsc /O2 /MD /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS ^
  /I"third_party\glfw\include" ^
  /I"third_party\glad\include" ^
  /I"third_party\glm" ^
  /I"src" ^
  src\main.cpp src\Scene.cpp src\Hud.cpp src\TextureGen.cpp third_party\glad\src\glad.c ^
  /Fe"build\backrooms.exe" /Fobuild\ ^
  /link /LIBPATH:"third_party\glfw\lib" glfw3.lib opengl32.lib gdi32.lib user32.lib shell32.lib

if errorlevel 1 (
  echo.
  echo [ERROR] Build failed. Check the compiler messages above.
  pause
  exit /b 1
)

echo [4/4] Done.  -^>  build\backrooms.exe
echo.
echo   play        : build\backrooms.exe
echo   fixed seed  : build\backrooms.exe --seed 20261201
echo   screenshots : build\backrooms.exe --capture --seed 20261201 --outdir docs\screenshots
echo   self test   : build\backrooms.exe --selftest 30
echo.
pause
