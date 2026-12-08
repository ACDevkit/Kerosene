@echo off
rem Builds ChaosAddon.asi. Run it from a "x64 Native Tools Command Prompt for VS" (it needs cl and lib).
rem It uses the ViceHook SDK in ..\..\sdk\vicehook; to use another, set VICEHOOK_SDK to the folder with inc\natives.h.
rem Then copy ChaosAddon.asi next to Kerosene.asi in the mods folder.
setlocal
cd /d "%~dp0"
where cl >nul 2>&1 || (echo cl not found: open the x64 Native Tools Command Prompt for VS first & exit /b 1)
if "%VICEHOOK_SDK%"=="" set "VICEHOOK_SDK=%~dp0..\..\sdk\vicehook"
if not exist "%VICEHOOK_SDK%\inc\natives.h" (echo Can't find %VICEHOOK_SDK%\inc\natives.h & exit /b 1)
set "VHLIBDIR=%VICEHOOK_SDK%"
if not exist "%VICEHOOK_SDK%\ViceHook.lib" (
  lib /nologo /machine:x64 /def:"%VICEHOOK_SDK%\ViceHook.def" /out:ViceHook.lib >nul || exit /b 1
  set "VHLIBDIR=%~dp0"
)
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /D_CRT_SECURE_NO_WARNINGS /I..\..\include /I"%VICEHOOK_SDK%\inc" chaos_addon.cpp /Fe:ChaosAddon.asi /link /NOLOGO /LIBPATH:"%VHLIBDIR%" ViceHook.lib user32.lib
if errorlevel 1 exit /b 1
del chaos_addon.obj ChaosAddon.exp ChaosAddon.lib ViceHook.lib 2>nul
echo Built ChaosAddon.asi
