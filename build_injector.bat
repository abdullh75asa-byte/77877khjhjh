@echo off
setlocal EnableDelayedExpansion
cd /d "%~dp0"

set "OUT=..\dist"
if not exist "%OUT%" mkdir "%OUT%"

rem ---- 1) ابحث عن Visual Studio عبر vswhere ----
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :novs

set "VSPATH="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH goto :novs

set "VCVARS=%VSPATH%\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" goto :novs

rem ---- 2) هيئ بيئة x64 ----
call "%VCVARS%" >nul
where cl >nul 2>&1
if errorlevel 1 goto :novs

rem ---- 3) ابنِ إلى dist ----
echo [*] compiling %OUT%\premium_menu_loader.exe
cl /nologo /std:c++20 /EHsc /O2 /MT /GS- /DNDEBUG /DWIN32_LEAN_AND_MEAN ^
   Injector.cpp /Fe:"%OUT%\premium_menu_loader.exe" ^
   /link /INCREMENTAL:NO kernel32.lib ntdll.lib psapi.lib tlhelp32.lib

if errorlevel 1 (
  echo.
  echo [x] BUILD FAILED
  pause
  exit /b 1
)

echo.
echo [+] %OUT%\premium_menu_loader.exe ready
pause
exit /b 0

:novs
echo.
echo [x] MSVC x64 toolset not found.
echo     winget install Microsoft.VisualStudio.2022.BuildTools --override "--add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
echo.
pause
exit /b 1