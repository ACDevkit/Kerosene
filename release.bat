@echo off
rem Kerosene - make the ready-to-install release zip: dist\Kerosene-<version>.zip
rem
rem   Double-click this file.
rem
rem It builds Kerosene.asi (build.bat), then packs it with ViceHook.dll, ViceHook's larp loader
rem (larp\bin\xinput1_4.dll), the data folder, the install guide and the licences. ViceHook is not
rem built here: put the files you ship at build\ViceHook.dll and build\xinput1_4.dll, or set
rem VICEHOOK_DLL and VICEHOOK_LOADER to their paths.
setlocal EnableExtensions
cd /d "%~dp0"
echo %CMDCMDLINE% | findstr /I /C:"/c " >nul && set "PAUSE_AT_END=1"

rem ---- Version, from src\version.h -------------------------------------------------------------
set "VER="
for /f "tokens=3" %%V in ('findstr /c:"KEROSENE_VERSION_STRING" src\version.h') do set "VER=%%~V"
if not defined VER (echo Could not read the version from src\version.h & goto fail)
echo Kerosene %VER%

rem ---- 1. Build ---------------------------------------------------------------------------------
cmd /d /c "build.bat < nul"
if errorlevel 1 goto fail
if not exist build\Kerosene.asi (echo build\Kerosene.asi is missing & goto fail)

rem ---- 2. ViceHook.dll ----------------------------------------------------------------------------
if "%VICEHOOK_DLL%"=="" set "VICEHOOK_DLL=%~dp0build\ViceHook.dll"
if not exist "%VICEHOOK_DLL%" (
  echo ViceHook.dll not found at %VICEHOOK_DLL%
  echo Put the ViceHook.dll to ship at build\ViceHook.dll, or set VICEHOOK_DLL.
  goto fail
)
if "%VICEHOOK_LOADER%"=="" set "VICEHOOK_LOADER=%~dp0build\xinput1_4.dll"
if not exist "%VICEHOOK_LOADER%" (
  echo ViceHook's larp loader not found at %VICEHOOK_LOADER%
  echo Build ViceHook's ViceHookLoader target and put xinput1_4.dll at build\xinput1_4.dll, or set VICEHOOK_LOADER.
  goto fail
)

rem ---- 3. Lay out the package -----------------------------------------------------------------
set "NAME=Kerosene-%VER%"
set "STAGE=%~dp0dist\%NAME%"
if exist "%STAGE%" rmdir /s /q "%STAGE%"
if exist "dist\%NAME%.zip" del /q "dist\%NAME%.zip"
mkdir "%STAGE%\mods\Kerosene" "%STAGE%\licenses" "%STAGE%\larp\bin" || goto fail
copy /y build\Kerosene.asi "%STAGE%\mods\" >nul || goto fail
copy /y "%VICEHOOK_DLL%" "%STAGE%\mods\ViceHook.dll" >nul || goto fail
copy /y "%VICEHOOK_LOADER%" "%STAGE%\larp\bin\xinput1_4.dll" >nul || goto fail
xcopy /e /i /q /y data "%STAGE%\mods\Kerosene" >nul || goto fail
copy /y release\INSTALL.txt "%STAGE%\INSTALL.txt" >nul || goto fail
copy /y CHANGELOG.md "%STAGE%\CHANGELOG.md" >nul || goto fail
copy /y LICENSE "%STAGE%\licenses\Kerosene-LICENSE.txt" >nul || goto fail
copy /y sdk\vicehook\LICENSE "%STAGE%\licenses\ViceHook-LICENSE.txt" >nul || goto fail
copy /y sdk\vicehook\NOTICE.md "%STAGE%\licenses\ViceHook-NOTICE.md" >nul || goto fail
copy /y release\THIRD-PARTY.txt "%STAGE%\licenses\THIRD-PARTY.txt" >nul || goto fail
rem The version goes into the install guide's first line.
powershell -NoProfile -Command "$p='%STAGE%\INSTALL.txt'; (Get-Content -Raw $p).Replace('{VERSION}','%VER%') | Set-Content -NoNewline $p" || goto fail

rem ---- 4. Zip -----------------------------------------------------------------------------------
rem Windows 10 and 11 ship tar.exe, which writes a standard zip.
tar -a -c -f "%~dp0dist\%NAME%.zip" -C "%STAGE%" INSTALL.txt CHANGELOG.md mods larp licenses || goto fail
powershell -NoProfile -Command "(Get-FileHash -Algorithm SHA256 '%~dp0dist\%NAME%.zip').Hash.ToLower() + '  %NAME%.zip' | Set-Content -NoNewline '%~dp0dist\%NAME%.zip.sha256'"

echo.
echo Made dist\%NAME%.zip
goto done

:fail
echo.
echo Release stopped.
set "FAILED=1"

:done
if defined PAUSE_AT_END (
  echo.
  pause
)
if defined FAILED exit /b 1
exit /b 0
