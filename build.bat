@echo off
rem Kerosene - build Kerosene.asi with MSVC.
rem Double-click this file, or run it from a command prompt in this folder.
rem Set VICEHOOK_SDK to your ViceHook SDK folder (the one with inc\natives.h and ViceHook.lib)
rem if it isn't ..\vicehook\SDK.
setlocal EnableExtensions
cd /d "%~dp0"

rem A double-clicked .bat is launched with cmd /c, which closes the window the moment we exit.
echo %CMDCMDLINE% | findstr /I /C:"/c " >nul && set "PAUSE_AT_END=1"

if "%VICEHOOK_SDK%"=="" set "VICEHOOK_SDK=%~dp0..\vicehook\SDK"

where cl >nul 2>&1
if not errorlevel 1 goto have_cl
set "VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" set "VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" set "VCVARS=%ProgramFiles%\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
  echo cl.exe is not on PATH, and Visual Studio 2022's x64 tools were not found.
  echo Install the "Desktop development with C++" workload, or run this from
  echo the "x64 Native Tools Command Prompt for VS 2022".
  goto fail
)
echo Loading the Visual Studio x64 compiler...
call "%VCVARS%" >nul
where cl >nul 2>&1
if errorlevel 1 (
  echo The Visual Studio tools loaded, but cl.exe is still not available.
  goto fail
)
:have_cl

if not exist "%VICEHOOK_SDK%\inc\natives.h" (
  echo Can't find the ViceHook SDK.
  echo.
  echo Looked for:
  echo   %VICEHOOK_SDK%\inc\natives.h
  echo.
  echo That folder is not on this PC. Put the SDK there, or set VICEHOOK_SDK to the
  echo folder that contains inc\natives.h and ViceHook.lib, then run this again.
  goto fail
)

if not exist build mkdir build
echo Building Kerosene.asi...
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /W3 /D_CRT_SECURE_NO_WARNINGS /I"%VICEHOOK_SDK%\inc" /Isrc /Fobuild\ src\*.cpp /link /LIBPATH:"%VICEHOOK_SDK%" /LIBPATH:"%VICEHOOK_SDK%\lib" ViceHook.lib user32.lib gdi32.lib /OUT:build\Kerosene.asi
if errorlevel 1 goto fail

echo.
echo Built build\Kerosene.asi
echo Install: copy build\Kerosene.asi and the Kerosene folder from data\ into %%LOCALAPPDATA%%\victory\mods
goto done

:fail
echo.
echo Build stopped.
set "BUILD_FAILED=1"

:done
if defined PAUSE_AT_END (
  echo.
  pause
)
if defined BUILD_FAILED exit /b 1
exit /b 0
