@echo off
rem =================================================================================================
rem  Kerosene {VERSION} - installer
rem
rem  Extract the zip, then double-click this file. It finds your emulator's folder, copies Kerosene in,
rem  and leaves exactly one copy of Kerosene and one of ViceHook there, so nothing runs twice.
rem
rem  What it does, and nothing else:
rem   - works only in this folder and your emulator's folder: no admin rights, no internet, no registry;
rem   - copies Kerosene.asi, ViceHook.dll and the Kerosene folder (from the larp zip also
rem     bin\xinput1_4.dll, the small loader that starts ViceHook under larp; under Vodka it goes
rem     beside vodka.exe instead, which has no bin folder);
rem   - moves second copies of Kerosene or ViceHook out of the mods folder (an older Kerosene.asi kept
rem     under another name, ViceVI.asi, "ViceHook - Copy.dll", ...);
rem   - saves everything it replaces or moves in a Kerosene-backup folder next to the mods folder
rem     (the last 3 installs are kept), so you can put anything back;
rem   - keeps your settings, bookmarks and saved outfits (they aren't in the zip);
rem   - remembers your larp folder in %LOCALAPPDATA%\Kerosene\installer-larp-folder.txt (Vodka's in
rem     installer-vodka-folder.txt) for next time.
rem  Rather do it by hand? INSTALL.txt has the steps.
rem
rem  Options (double-clicking needs none):
rem    install.bat victory, darner or both     which emulator (foxhound and Ocean Drive use VIctory's folder)
rem    install.bat "D:\Games\larp"              which larp folder (larp zip)
rem    install.bat "D:\Games\Nerr-Windows-x64"  Nerr's folder works too: Kerosene goes into its runtime folder
rem    install.bat "D:\Games\vodka"             Vodka's folder works too (the one with vodka.exe; larp zip)
rem    /y          don't ask; install into what it finds (stops if that isn't clear)
rem    /nopause    don't wait for a key at the end
rem =================================================================================================
setlocal EnableExtensions DisableDelayedExpansion
set "VER={VERSION}"
if "%VER:~0,1%"=="{" set "VER=dev"
title Kerosene %VER% installer

set "SRC=%~dp0"
set "SRC=%SRC:~0,-1%"
set "YES="
set "NOPAUSE="
set "WANT="
set "RC=0"
set "NOTE_SRC="
set "VODKA="
set "LARP="
set /a NDONE=0, NMOVED=0, NC=0

:args
if "%~1"=="" goto args_done
if /i "%~1"=="/y" set "YES=1" & shift & goto args
if /i "%~1"=="-y" set "YES=1" & shift & goto args
if /i "%~1"=="/nopause" set "NOPAUSE=1" & shift & goto args
if /i "%~1"=="-nopause" set "NOPAUSE=1" & shift & goto args
set "WANT=%~1"
shift
goto args
:args_done

echo.
echo  Kerosene %VER% installer
echo  =========================
echo.

if not exist "%SRC%\mods\Kerosene.asi" goto no_files
if not exist "%SRC%\mods\ViceHook.dll" goto no_files
if not exist "%SRC%\mods\Kerosene\" goto no_files

rem A name for this install's backup folder. Sortable, so only the newest 3 are kept.
set "STAMP="
for /f "delims=" %%T in ('powershell -NoProfile -NonInteractive -Command "Get-Date -Format yyyy-MM-dd_HHmmss" 2^>nul') do set "STAMP=%%T"
if not defined STAMP set "STAMP=install-%RANDOM%%RANDOM%"

if exist "%SRC%\bin\xinput1_4.dll" goto larp


rem =================================================================================================
rem  VIctory, foxhound, Ocean Drive and darner: %LOCALAPPDATA%\victory\mods and %LOCALAPPDATA%\darner\mods
rem =================================================================================================
:vd
echo  This zip is for VIctory, foxhound, Ocean Drive and darner.
echo.
set "VIC=%LOCALAPPDATA%\victory"
set "DAR=%LOCALAPPDATA%\darner"
set "DO_V="
set "DO_D="
if /i "%WANT%"=="victory" set "DO_V=1"
if /i "%WANT%"=="foxhound" set "DO_V=1"
if /i "%WANT%"=="oceandrive" set "DO_V=1"
if /i "%WANT%"=="darner" set "DO_D=1"
if /i "%WANT%"=="both" set "DO_V=1" & set "DO_D=1"
if defined WANT if not defined DO_V if not defined DO_D goto vd_bad_option
if defined WANT goto vd_go

set "HAVE_V="
set "HAVE_D="
if exist "%VIC%\" set "HAVE_V=1"
if exist "%DAR%\" set "HAVE_D=1"
if defined HAVE_V if defined HAVE_D goto vd_both
if defined HAVE_V goto vd_only_v
if defined HAVE_D goto vd_only_d
goto vd_none

:vd_both
echo  Found both emulators' folders:
echo    [1] VIctory, foxhound or Ocean Drive:  "%VIC%\mods"
echo    [2] darner:                            "%DAR%\mods"
echo    [3] both
if defined YES set "DO_V=1" & set "DO_D=1" & goto vd_go
choice /c 123Q /n /m " Install into which? Press 1, 2 or 3 (Q quits): "
if errorlevel 4 goto cancelled
if errorlevel 3 set "DO_V=1" & set "DO_D=1" & goto vd_go
if errorlevel 2 set "DO_D=1" & goto vd_go
set "DO_V=1"
goto vd_go

:vd_only_v
echo  Found VIctory's folder (foxhound and Ocean Drive use it too):
echo    "%VIC%\mods"
if defined YES set "DO_V=1" & goto vd_go
choice /c YDQ /n /m " Install there? Y = yes, D = darner instead, Q = quit: "
if errorlevel 3 goto cancelled
if errorlevel 2 set "DO_D=1" & goto vd_go
set "DO_V=1"
goto vd_go

:vd_only_d
echo  Found darner's folder:
echo    "%DAR%\mods"
if defined YES set "DO_D=1" & goto vd_go
choice /c YVQ /n /m " Install there? Y = yes, V = VIctory / foxhound / Ocean Drive instead, Q = quit: "
if errorlevel 3 goto cancelled
if errorlevel 2 set "DO_V=1" & goto vd_go
set "DO_D=1"
goto vd_go

:vd_none
echo  There's no VIctory or darner folder in "%LOCALAPPDATA%" yet.
echo  Start your emulator once so it makes its folder, or choose one below to make its mods folder now.
echo  Playing under larp (CNF), GIMZZY's larp build, larp-amd, Nerr or Vodka? Download the larp zip instead.
if defined YES set "RC=1" & goto end
echo    [1] VIctory, foxhound or Ocean Drive
echo    [2] darner
choice /c 12Q /n /m " Make the mods folder for which? Press 1 or 2 (Q quits): "
if errorlevel 3 goto cancelled
if errorlevel 2 set "DO_D=1" & goto vd_go
set "DO_V=1"
goto vd_go

:vd_bad_option
echo  "%WANT%" isn't an option for this zip. Use victory, darner or both.
echo  For larp (CNF), GIMZZY's larp build, larp-amd, Nerr or Vodka, download the larp zip: it has its own install.bat.
set "RC=1"
goto end

:vd_go
call :wait_closed victory.exe darner.exe
if "%RC%"=="1" goto end
if defined DO_V call :install_mods "%VIC%\mods" "VIctory / foxhound / Ocean Drive" "%VIC%" "F7"
if "%RC%"=="1" goto finish
if defined DO_D call :install_mods "%DAR%\mods" "darner" "%DAR%" "F6 (darner keeps F7 for itself)"
goto finish


rem =================================================================================================
rem  larp (CNF), GIMZZY's larp build, larp-amd: the folder with bin\larp.exe
rem  Nerr: the same layout one folder down, in Nerr-Windows-x64\runtime (bin\larp.exe, mods\ beside it)
rem  Vodka (skuza's fork of larp): the folder with vodka.exe. It has no bin folder: the zip's
rem  bin\xinput1_4.dll goes beside vodka.exe, mods\ next to it (:install_vodka)
rem  LARP is the folder found, whichever of these it is; :kind says which.
rem =================================================================================================
:larp
echo  This zip is for larp (CNF), GIMZZY's larp build, larp-amd, Nerr and Vodka.
echo.
if defined WANT goto larp_given
rem Extracted into larp's or Vodka's folder, or into a folder inside it?
call :is_larp "%SRC%" && goto larp_here
call :is_larp "%SRC%\.." && goto larp_here
call :is_vodka "%SRC%" && goto larp_here_vodka
call :is_vodka "%SRC%\.." && goto larp_here_vodka
echo  Looking for larp, Nerr and Vodka...
call :larp_running
call :vodka_running
call :larp_remembered
call :vodka_remembered
call :vodka_launcher_config
call :larp_scan
echo.
if %NC%==0 goto larp_none
if %NC%==1 goto larp_found_one
goto larp_choose

:larp_given
call :is_larp "%WANT%" && goto larp_go
call :is_vodka "%WANT%" && goto larp_given_vodka
echo  "%WANT%" isn't larp's or Vodka's folder: there's no bin\larp.exe (runtime\bin\larp.exe for Nerr)
echo  or vodka.exe in it.
set "RC=1"
goto end
:larp_given_vodka
set "LARP=%VODKA%"
goto larp_go

:larp_here_vodka
set "LARP=%VODKA%"
:larp_here
call :kind "%LARP%"
echo  This zip was extracted into %KIND%'s folder:
goto larp_confirm

:larp_found_one
call set "LARP=%%CAND1%%"
call :kind "%LARP%"
echo  Found %KIND%:

:larp_confirm
echo    "%LARP%"
if defined YES goto larp_go
choice /c YNQ /n /m " Install there? Y = yes, N = another folder, Q = quit: "
if errorlevel 3 goto cancelled
if errorlevel 2 goto larp_ask
goto larp_go

:larp_none
echo  Couldn't find larp's, Nerr's or Vodka's folder by itself.
if defined YES set "RC=1" & goto end
goto larp_ask

:larp_choose
echo  Found more than one:
set /a NN=NC
if %NN% GTR 9 set /a NN=9
set /a I=0
:larp_choose_list
set /a I+=1
if %I% GTR %NN% goto larp_choose_ask
call set "P=%%CAND%I%%%"
call :kind "%P%"
echo    [%I%] %KIND%: "%P%"
goto larp_choose_list
:larp_choose_ask
if defined YES goto larp_too_many
echo    [A] all of them   [O] another folder   [Q] quit
set "KEYS=123456789"
call set "KEYS=%%KEYS:~0,%NN%%%"
choice /c %KEYS%AOQ /n /m " Install into which? "
set /a PICK=%ERRORLEVEL%
set /a K_ALL=NN+1, K_OTHER=NN+2
if %PICK% GTR %K_OTHER% goto cancelled
if %PICK%==%K_OTHER% goto larp_ask
if %PICK%==%K_ALL% goto larp_all
call set "LARP=%%CAND%PICK%%%"
goto larp_go

:larp_too_many
echo  Name the folder to use:  install.bat /y "D:\path\to\larp"   (or Nerr's, or Vodka's)
set "RC=1"
goto end

:larp_ask
echo.
echo  Drag the folder onto this window (or paste its path), then press Enter:
echo    larp: the folder with series-x.cmd (play.cmd in GIMZZY's build) and a "bin" folder;
echo    Nerr: the Nerr-Windows-x64 folder (the one with Nerr Launcher.exe);
echo    Vodka: the folder with vodka.exe and vodka-launcher.exe (or vodka.exe itself).
echo  Leave it empty and press Enter to quit.
set "P="
set /p "P= Folder: "
if not defined P goto cancelled
set "P=%P:"=%"
if not defined P goto cancelled
call :is_larp "%P%" && goto larp_go
call :is_vodka "%P%" && goto larp_given_vodka
echo  There's no bin\larp.exe (runtime\bin\larp.exe for Nerr) or vodka.exe in "%P%".
goto larp_ask

:larp_all
set /a J=0
:larp_all_next
set /a J+=1
if %J% GTR %NC% goto finish
call set "LARP=%%CAND%J%%%"
call :install_any "%LARP%"
if "%RC%"=="1" goto finish
goto larp_all_next

:larp_go
call :install_any "%LARP%"
goto finish


rem =================================================================================================
rem  The end
rem =================================================================================================
:finish
echo.
if "%RC%"=="1" goto finish_failed
if %NDONE%==0 goto finish_nothing
echo  Done: Kerosene %VER% is installed.
if %NMOVED% GTR 0 echo  Extra copies moved out so nothing runs twice: %NMOVED% (they're in the Kerosene-backup folder).
if defined NOTE_SRC echo  You extracted the zip into the mods folder. Nothing loads from it there: you can delete "%SRC%" now.
echo  Start the game: a message says "Kerosene ... ready". Controls and help: INSTALL.txt, https://kerosene.gg
goto end

:finish_nothing
echo  Nothing was installed.
goto end

:finish_failed
echo  The install stopped. Files changed so far were saved in the Kerosene-backup folder named above.
echo  INSTALL.txt shows how to install by hand. Help: https://kerosene.gg/support/
goto end

:no_files
echo  The Kerosene files aren't next to install.bat.
echo  Extract the whole zip first (right-click it, Extract All...), then run install.bat from the
echo  extracted folder. Running it from inside the zip doesn't work.
set "RC=1"
goto end

:cancelled
echo.
echo  Cancelled. Nothing was changed.
goto end

:end
if not defined NOPAUSE echo.
if not defined NOPAUSE pause
endlocal & exit /b %RC%


rem =================================================================================================
rem  Subroutines
rem =================================================================================================

rem ---- Install into one mods folder ---------------------------------------------------------------
rem %1 the mods folder   %2 what it's for   %3 the folder Kerosene-backup goes in   %4 the menu key, or ""
:install_mods
set "T=%~f1"
set "BKROOT=%~f3\Kerosene-backup"
set "BK=%BKROOT%\%STAMP%"
echo.
echo  %~2:
echo    "%T%"
set "SAME="
if /i "%T%"=="%SRC%\mods" set "SAME=1"
if not exist "%T%\" mkdir "%T%" 2>nul
if not exist "%T%\" goto im_cant_make
call :in_use "%T%\ViceHook.dll" && goto im_in_use
call :in_use "%T%\Kerosene.asi" && goto im_in_use
rem Second copies of Kerosene: any other .asi with Kerosene's code in it. ViceHook loads every .asi in
rem this folder, so each one would run Kerosene again.
for %%F in ("%T%\*.asi") do call :check_asi "%%~fF"
if "%RC%"=="1" exit /b 1
rem Second copies of ViceHook: the emulator loads every .dll here, and each ViceHook loads the plugins again.
for %%F in ("%T%\*.dll") do call :check_dll "%%~fF"
if "%RC%"=="1" exit /b 1
rem The zip's mods folder copied into the mods folder (mods\mods): nothing in it loads, but it's a second copy.
if exist "%T%\mods\Kerosene.asi" if /i not "%T%\mods"=="%SRC%\mods" call :to_backup "%T%\mods" "a second copy in mods\mods"
if "%RC%"=="1" exit /b 1
for /d %%D in ("%T%\Kerosene-*") do call :stray_zip "%%~fD"
if defined SAME goto im_check
rem Save what gets replaced, then copy.
call :save_file "%T%\Kerosene.asi" "%SRC%\mods\Kerosene.asi"
if "%RC%"=="1" exit /b 1
call :save_file "%T%\ViceHook.dll" "%SRC%\mods\ViceHook.dll"
if "%RC%"=="1" exit /b 1
if exist "%T%\Kerosene\" call :save_dir "%T%\Kerosene"
if "%RC%"=="1" exit /b 1
copy /y "%SRC%\mods\Kerosene.asi" "%T%\Kerosene.asi" >nul 2>&1 || goto im_copy_failed
copy /y "%SRC%\mods\ViceHook.dll" "%T%\ViceHook.dll" >nul 2>&1 || goto im_copy_failed
xcopy /e /i /q /y "%SRC%\mods\Kerosene" "%T%\Kerosene" >nul 2>&1 || goto im_copy_failed
:im_check
fc /b "%SRC%\mods\Kerosene.asi" "%T%\Kerosene.asi" >nul 2>&1 || goto im_copy_failed
fc /b "%SRC%\mods\ViceHook.dll" "%T%\ViceHook.dll" >nul 2>&1 || goto im_copy_failed
if not exist "%T%\Kerosene\banner.png" goto im_copy_failed
echo    Installed: Kerosene.asi, ViceHook.dll and the Kerosene folder.
if exist "%BK%\" echo    Old files saved in "%BK%"
if not "%~4"=="" echo    In game, open the menu with %~4.
set /a NDONE+=1
call :prune
exit /b 0

:im_cant_make
echo    Couldn't make this folder. Is the path right, and can you write there?
set "RC=1"
exit /b 1

:im_in_use
echo    Kerosene or ViceHook here is in use (or read-only). Close the game, then run install.bat again.
set "RC=1"
exit /b 1

:im_copy_failed
echo    Copying failed: is the disk full, or the game still running? Close the game and run install.bat again.
set "RC=1"
exit /b 1

rem ---- Install into one larp folder ---------------------------------------------------------------
rem %1 larp's folder (the one with bin\larp.exe)
:install_larp
if "%~1"=="" set "RC=1" & exit /b 1
set "R=%~f1"
if "%R:~-1%"=="\" set "R=%R:~0,-1%"
set "LD=%R%\bin\xinput1_4.dll"
set "LD_SAME="
rem Nerr: R is Nerr-Windows-x64\runtime; Nerr Launcher.exe is one folder up.
set "NERR="
for %%I in ("%R%\..") do set "NROOT=%%~fI"
if "%NROOT:~-1%"=="\" set "NROOT=%NROOT:~0,-1%"
if exist "%NROOT%\Nerr Launcher.exe" set "NERR=1"
call :wait_closed larp.exe
if "%RC%"=="1" exit /b 1
call :in_use "%LD%" && goto il_in_use
rem bin\xinput1_4.dll: Kerosene's loader, an older ViceHook loader, or another mod's file of that name?
if not exist "%LD%" goto il_mods
fc /b "%SRC%\bin\xinput1_4.dll" "%LD%" >nul 2>&1 && set "LD_SAME=1"
if defined LD_SAME goto il_mods
if exist "%R%\mods\ViceHookLoader.log" goto il_mods
if exist "%R%\mods\ViceHook.dll" goto il_mods
echo.
echo  "%R%"
echo    bin\xinput1_4.dll is already there and it isn't ViceHook's loader (another mod's?).
echo    Kerosene needs that file. If you go on, the old one is saved in the Kerosene-backup folder.
if defined YES goto il_mods
choice /c YN /n /m "    Replace it? (Y/N) "
if errorlevel 2 goto il_skipped
:il_mods
call :install_mods "%R%\mods" "larp" "%R%" ""
if "%RC%"=="1" exit /b 1
if defined LD_SAME goto il_loader_ok
if /i "%SRC%"=="%R%" goto il_loader_ok
call :save_file "%LD%" "%SRC%\bin\xinput1_4.dll"
if "%RC%"=="1" exit /b 1
copy /y "%SRC%\bin\xinput1_4.dll" "%LD%" >nul 2>&1 || goto im_copy_failed
:il_loader_ok
fc /b "%SRC%\bin\xinput1_4.dll" "%LD%" >nul 2>&1 || goto im_copy_failed
echo    Installed: bin\xinput1_4.dll (the loader that starts ViceHook when larp starts).
rem Kerosene or ViceHook put where nothing loads them (bin\, or larp's folder itself).
for %%F in ("%R%\bin\Kerosene.asi" "%R%\Kerosene.asi") do if exist "%%~F" call :to_backup "%%~F" "a Kerosene.asi in the wrong folder"
for %%F in ("%R%\bin\ViceHook.dll" "%R%\ViceHook.dll") do if exist "%%~F" call :to_backup "%%~F" "a ViceHook.dll in the wrong folder"
if "%RC%"=="1" exit /b 1
if defined NERR call :nerr_extras
if "%RC%"=="1" exit /b 1
if not defined NERR echo    In game, open the menu with F5 (larp keeps F7 for its first-person view).
if not exist "%LOCALAPPDATA%\Kerosene\" mkdir "%LOCALAPPDATA%\Kerosene" 2>nul
> "%LOCALAPPDATA%\Kerosene\installer-larp-folder.txt" echo "%R%"
exit /b 0

:il_in_use
echo.
echo  "%R%"
echo    bin\xinput1_4.dll is in use: close larp, then run install.bat again.
set "RC=1"
exit /b 1

:il_skipped
echo    Skipped this folder; nothing was changed in it.
exit /b 0

rem ---- Nerr only: notes, and Kerosene copied by hand into Nerr's own folder (nothing loads it there) ---
:nerr_extras
if /i "%SRC%"=="%NROOT%" goto nerr_notes
for %%F in ("%NROOT%\mods\Kerosene.asi" "%NROOT%\mods\ViceHook.dll" "%NROOT%\mods\Kerosene") do if exist "%%~F" call :to_backup "%%~F" "a copy in Nerr's own folder, where nothing loads it,"
if "%RC%"=="1" exit /b 1
if exist "%NROOT%\bin\xinput1_4.dll" fc /b "%SRC%\bin\xinput1_4.dll" "%NROOT%\bin\xinput1_4.dll" >nul 2>&1 && call :to_backup "%NROOT%\bin\xinput1_4.dll" "a loader in Nerr's own folder, where nothing loads it,"
if "%RC%"=="1" exit /b 1
:nerr_notes
echo    Nerr: Kerosene is in its runtime folder. Start the game from Nerr Launcher as usual.
echo    In game, open the menu with F5 (Nerr keeps F7 for Menyoo). Nerr's F4 is its pipeline panel: if
echo    Ghost Observer's F4 gets in the way, change it in Kerosene's Menu Settings, Hotkeys.
if /i "%SRC%"=="%NROOT%" echo    You extracted the zip into Nerr's own folder: the bin and mods folders it made there aren't used.
set "NM="
findstr /r /i /c:"^ *load_mods *= *on" /c:"^ *load_mods *= *1" /c:"^ *load_mods *= *true" "%R%\options.ini" >nul 2>&1 && set "NM=1"
for /d %%T in ("%R%\data\*") do findstr /r /i /c:"^ *load_mods *= *on" /c:"^ *load_mods *= *1" /c:"^ *load_mods *= *true" "%%~fT\settings.ini" >nul 2>&1 && set "NM=1"
if defined NM echo    Note: Nerr's own "Load local DLL and ASI mods" is on. Kerosene doesn't need it: turn it off in Nerr Launcher or F1, or Kerosene may load twice.
exit /b 0

rem ---- Is %1 larp's folder (or its bin folder, or Nerr's folder)? Sets LARP to larp's folder. -------
:is_larp
if "%~1"=="" exit /b 1
set "P=%~f1"
if "%P:~-1%"=="\" set "P=%P:~0,-1%"
if exist "%P%\bin\larp*.exe" goto is_larp_yes
rem Nerr: its folder has runtime\bin\larp.exe; Kerosene goes into runtime (laid out like larp's folder).
if exist "%P%\runtime\bin\larp*.exe" set "P=%P%\runtime" & goto is_larp_yes
if not exist "%P%\larp*.exe" exit /b 1
for %%I in ("%P%") do set "PN=%%~nxI"
if /i not "%PN%"=="bin" exit /b 1
for %%I in ("%P%\..") do set "P=%%~fI"
if "%P:~-1%"=="\" set "P=%P:~0,-1%"
:is_larp_yes
set "LARP=%P%"
exit /b 0

rem ---- Install into one Vodka folder --------------------------------------------------------------
rem %1 Vodka's folder (the one with vodka.exe; bin\ when Vodka runs from a bin folder)
:install_vodka
if "%~1"=="" set "RC=1" & exit /b 1
set "R=%~f1"
if "%R:~-1%"=="\" set "R=%R:~0,-1%"
set "LD=%R%\xinput1_4.dll"
set "LD_SAME="
call :wait_closed vodka.exe
if "%RC%"=="1" exit /b 1
rem Vodka releases before the rename ran as larp.exe (beside vodka-launcher.exe).
if not exist "%R%\vodka.exe" call :wait_closed larp.exe
if "%RC%"=="1" exit /b 1
call :in_use "%LD%" && goto iv_in_use
rem xinput1_4.dll: Kerosene's loader, an older ViceHook loader, or another mod's file of that name?
rem (Vodka itself doesn't ship one: it uses Windows' own.)
if not exist "%LD%" goto iv_mods
fc /b "%SRC%\bin\xinput1_4.dll" "%LD%" >nul 2>&1 && set "LD_SAME=1"
if defined LD_SAME goto iv_mods
if exist "%R%\mods\ViceHookLoader.log" goto iv_mods
if exist "%R%\mods\ViceHook.dll" goto iv_mods
echo.
echo  "%R%"
echo    xinput1_4.dll is already there and it isn't ViceHook's loader (another mod's?).
echo    Kerosene needs that file. If you go on, the old one is saved in the Kerosene-backup folder.
if defined YES goto iv_mods
choice /c YN /n /m "    Replace it? (Y/N) "
if errorlevel 2 goto iv_skipped
:iv_mods
call :install_mods "%R%\mods" "Vodka" "%R%" ""
if "%RC%"=="1" exit /b 1
if defined LD_SAME goto iv_loader_ok
call :save_file "%LD%" "%SRC%\bin\xinput1_4.dll"
if "%RC%"=="1" exit /b 1
copy /y "%SRC%\bin\xinput1_4.dll" "%LD%" >nul 2>&1 || goto im_copy_failed
:iv_loader_ok
fc /b "%SRC%\bin\xinput1_4.dll" "%LD%" >nul 2>&1 || goto im_copy_failed
echo    Installed: xinput1_4.dll beside vodka.exe (the zip's bin\xinput1_4.dll: Vodka has no bin folder,
echo    it loads the copy beside vodka.exe).
if /i "%SRC%"=="%R%" echo    You extracted the zip into Vodka's folder: the bin folder it made there isn't used.
rem Kerosene or ViceHook put where nothing loads them (Vodka's folder itself, a bin folder beside it).
for %%F in ("%R%\Kerosene.asi" "%R%\bin\Kerosene.asi") do if exist "%%~F" call :to_backup "%%~F" "a Kerosene.asi in the wrong folder"
for %%F in ("%R%\ViceHook.dll" "%R%\bin\ViceHook.dll") do if exist "%%~F" call :to_backup "%%~F" "a ViceHook.dll in the wrong folder"
if "%RC%"=="1" exit /b 1
rem The loader looks in the folder above for mods\ViceHook.dll first (that's larp's layout): one there
rem would start instead of this one.
for %%I in ("%R%\..") do set "UP=%%~fI"
if "%UP:~-1%"=="\" set "UP=%UP:~0,-1%"
if /i not "%UP%"=="%R%" if exist "%UP%\mods\ViceHook.dll" call :vodka_up_warning
echo    In game, open the menu with F4 (Vodka keeps F5 to F10 for its own keys).
if not exist "%LOCALAPPDATA%\Kerosene\" mkdir "%LOCALAPPDATA%\Kerosene" 2>nul
> "%LOCALAPPDATA%\Kerosene\installer-vodka-folder.txt" echo "%R%"
exit /b 0

:vodka_up_warning
echo.
echo    Note: there's another ViceHook.dll in "%UP%\mods" (the folder above Vodka's).
echo    The loader starts that one, not this install, so Kerosene may be an older copy or not start.
echo    Move Vodka's folder out of "%UP%", or take that mods folder out of it. Nothing was changed there.
exit /b 0

:iv_in_use
echo.
echo  "%R%"
echo    xinput1_4.dll is in use: close Vodka, then run install.bat again.
set "RC=1"
exit /b 1

:iv_skipped
echo    Skipped this folder; nothing was changed in it.
exit /b 0

rem ---- Install into one folder :is_larp or :is_vodka found ------------------------------------------
:install_any
call :kind "%~1"
if "%KIND%"=="Vodka" goto install_any_vodka
call :install_larp "%~1"
exit /b
:install_any_vodka
call :install_vodka "%~1"
exit /b

rem ---- Which one is folder %1 (as :is_larp and :is_vodka set it)? Sets KIND: larp, Nerr or Vodka. ----
:kind
set "KIND=larp"
if exist "%~1\vodka.exe" set "KIND=Vodka" & exit /b 0
if exist "%~1\larp.exe" if exist "%~1\vodka-launcher.exe" set "KIND=Vodka" & exit /b 0
for %%I in ("%~1\..") do if exist "%%~fI\Nerr Launcher.exe" set "KIND=Nerr"
exit /b 0

rem ---- Is %1 Vodka's folder (or vodka.exe, or a folder with bin\vodka.exe)? Sets VODKA to the folder
rem      with vodka.exe in it. An older Vodka runs as larp.exe beside vodka-launcher.exe. -------------
:is_vodka
if "%~1"=="" exit /b 1
set "VP=%~f1"
if "%VP:~-1%"=="\" set "VP=%VP:~0,-1%"
if exist "%VP%\" goto is_vodka_dir
rem A file: vodka.exe itself (dragged onto the window)
if /i not "%~nx1"=="vodka.exe" exit /b 1
set "VP=%~dp1"
set "VP=%VP:~0,-1%"
:is_vodka_dir
if exist "%VP%\vodka.exe" goto is_vodka_yes
if exist "%VP%\larp.exe" if exist "%VP%\vodka-launcher.exe" goto is_vodka_yes
if not exist "%VP%\bin\vodka.exe" exit /b 1
set "VP=%VP%\bin"
:is_vodka_yes
set "VODKA=%VP%"
exit /b 0

rem ---- Add the Vodka folder :is_vodka just found to the list ----------------------------------------
:add_vodka
call :add_cand "%VODKA%"
exit /b 0

rem ---- The folder Vodka's launcher plays from (launcher-config.json: paths.larpExe) ------------------
:vodka_launcher_config
if defined KEROSENE_LARP_SEARCH exit /b 0
for /f "delims=" %%P in ('powershell -NoProfile -NonInteractive -Command "foreach ($f in @((Join-Path $env:APPDATA 'app.skuza.vodka\launcher-config.json'), 'F:\UserData\larp-launcher\launcher-config.json')) { if (Test-Path -LiteralPath $f) { try { (Get-Content -Raw -LiteralPath $f | ConvertFrom-Json).paths.larpExe } catch {} } }" 2^>nul') do call :vodka_from_exe "%%P"
exit /b 0
:vodka_from_exe
if "%~1"=="" exit /b 0
call :is_vodka "%~dp1." && call :add_vodka
exit /b 0

rem ---- Vodka (or its launcher) running now? Its path names its folder. ------------------------------
:vodka_running
if defined KEROSENE_LARP_SEARCH exit /b 0
for /f "delims=" %%P in ('powershell -NoProfile -NonInteractive -Command "(Get-Process -Name 'vodka*','larp*' -ErrorAction SilentlyContinue).Path" 2^>nul') do call :vodka_from_exe "%%P"
exit /b 0

rem ---- The Vodka folder used last time --------------------------------------------------------------
:vodka_remembered
set "MEMO=%LOCALAPPDATA%\Kerosene\installer-vodka-folder.txt"
if not exist "%MEMO%" exit /b 0
set "M="
set /p M=<"%MEMO%"
if not defined M exit /b 0
set "M=%M:"=%"
if not defined M exit /b 0
call :is_vodka "%M%" && call :add_vodka
exit /b 0

rem ---- Add the larp folder :is_larp just found to the list (LARP is read here, after :is_larp set it) --
:add_larp
call :add_cand "%LARP%"
exit /b 0

rem ---- Add a larp folder to the list, once ---------------------------------------------------------
:add_cand
if "%~1"=="" exit /b 0
set "NEW=%~f1"
if "%NEW:~-1%"=="\" set "NEW=%NEW:~0,-1%"
set /a I=0
:add_cand_loop
set /a I+=1
if %I% GTR %NC% goto add_cand_new
call set "OLD=%%CAND%I%%%"
if /i "%OLD%"=="%NEW%" exit /b 0
goto add_cand_loop
:add_cand_new
set /a NC+=1
set "CAND%NC%=%NEW%"
exit /b 0

rem ---- larp running now? Its path names its folder. ------------------------------------------------
:larp_running
if defined KEROSENE_LARP_SEARCH exit /b 0
for /f "delims=" %%P in ('powershell -NoProfile -NonInteractive -Command "(Get-Process -Name 'larp*' -ErrorAction SilentlyContinue).Path" 2^>nul') do call :larp_running_one "%%P"
exit /b 0
:larp_running_one
call :is_larp "%~dp1." && call :add_larp
exit /b 0

rem ---- The larp folder used last time --------------------------------------------------------------
:larp_remembered
set "MEMO=%LOCALAPPDATA%\Kerosene\installer-larp-folder.txt"
if not exist "%MEMO%" exit /b 0
set "M="
set /p M=<"%MEMO%"
if not defined M exit /b 0
set "M=%M:"=%"
if not defined M exit /b 0
call :is_larp "%M%" && call :add_larp
exit /b 0

rem ---- Look for bin\larp.exe, Nerr's runtime\bin\larp.exe and Vodka's vodka.exe: Desktop, Downloads, Documents, Games, your user folder, and the top
rem      three folder levels of every fixed drive (not Windows, Program Files, ProgramData or Users). ----
:larp_scan
if defined KEROSENE_LARP_SEARCH goto larp_scan_custom
for %%R in ("%USERPROFILE%\Desktop" "%USERPROFILE%\Downloads" "%USERPROFILE%\Documents" "%USERPROFILE%\Games") do if exist "%%~R\" call :scan "%%~R" 3
if defined OneDrive for %%R in ("%OneDrive%\Desktop" "%OneDrive%\Documents") do if exist "%%~R\" call :scan "%%~R" 3
if exist "%USERPROFILE%\" call :scan "%USERPROFILE%" 1
set "DRIVES="
for /f "delims=" %%D in ('powershell -NoProfile -NonInteractive -Command "foreach ($d in [IO.DriveInfo]::GetDrives()) { if ($d.DriveType -eq 'Fixed' -and $d.IsReady) { $d.Name } }" 2^>nul') do set "DRIVES=1" & call :scan "%%D" 3
if not defined DRIVES if exist "%SystemDrive%\" call :scan "%SystemDrive%\" 3
exit /b 0
:larp_scan_custom
for %%R in ("%KEROSENE_LARP_SEARCH:;=" "%") do if exist "%%~R\" call :scan "%%~R" 3
exit /b 0

:scan
if exist "%~1\bin\larp*.exe" call :add_cand "%~1"
if exist "%~1\runtime\bin\larp*.exe" call :add_cand "%~1\runtime"
call :is_vodka "%~1" && call :add_vodka
if "%~2"=="0" exit /b 0
set /a SD=%~2-1
for /d %%S in ("%~1\*") do call :scan_dir "%%~fS" %SD%
exit /b 0
:scan_dir
for %%X in (Windows "Program Files" "Program Files (x86)" ProgramData Users AppData "$Recycle.Bin" "System Volume Information" Recovery PerfLogs WinSxS node_modules Kerosene-backup) do if /i "%~nx1"=="%%~X" exit /b 0
call :scan "%~1" %~2
exit /b 0

rem ---- A second copy of Kerosene? (an .asi other than Kerosene.asi with Kerosene's code in it) --------
:check_asi
if /i "%~nx1"=="Kerosene.asi" exit /b 0
findstr /m /l /c:"Despawn Previous" "%~1" >nul 2>&1 || exit /b 0
set "IS="
findstr /m /l /c:"[Kerosene] " "%~1" >nul 2>&1 && set "IS=1"
findstr /m /l /c:"[ViceVI]" "%~1" >nul 2>&1 && set "IS=1"
if not defined IS exit /b 0
call :to_backup "%~1" "a second copy of Kerosene"
exit /b 0

rem ---- A second copy of ViceHook? (a .dll other than ViceHook.dll with ViceHook's code in it) ---------
:check_dll
if /i "%~nx1"=="ViceHook.dll" exit /b 0
findstr /m /l /c:"no .asi plugins in the ViceHook folder" "%~1" >nul 2>&1 || exit /b 0
call :to_backup "%~1" "a second copy of ViceHook"
exit /b 0

rem ---- A whole extracted Kerosene zip inside the mods folder: nothing loads from it ----------------
:stray_zip
if not exist "%~1\mods\Kerosene.asi" exit /b 0
if /i "%~f1"=="%SRC%" set "NOTE_SRC=1" & exit /b 0
echo    Note: "%~nx1" here is an extracted Kerosene zip. Nothing loads from it: you can delete it.
exit /b 0

rem ---- Move a file or folder into this install's backup folder --------------------------------------
:to_backup
call :make_backup || exit /b 1
set "DEST=%BK%\%~nx1"
if exist "%DEST%" set "DEST=%BK%\%~n1-%RANDOM%%~x1"
move /y "%~1" "%DEST%" >nul 2>&1 || goto to_backup_failed
echo    Moved %~2 out: "%~nx1"
set /a NMOVED+=1
exit /b 0
:to_backup_failed
echo    Couldn't move "%~1" (in use?). Close the game and run install.bat again.
set "RC=1"
exit /b 1

rem ---- Save a copy of a file about to be replaced (unless it's the same file) ---------------------
:save_file
if not exist "%~1" exit /b 0
fc /b "%~1" "%~2" >nul 2>&1 && exit /b 0
call :make_backup || exit /b 1
copy /y "%~1" "%BK%\%~nx1" >nul 2>&1 && exit /b 0
echo    Couldn't save a copy of "%~1", so it wasn't replaced.
set "RC=1"
exit /b 1

:save_dir
call :make_backup || exit /b 1
xcopy /e /i /q /y "%~1" "%BK%\%~nx1" >nul 2>&1 && exit /b 0
echo    Couldn't save a copy of "%~1", so it wasn't replaced.
set "RC=1"
exit /b 1

:make_backup
if exist "%BK%\" exit /b 0
mkdir "%BK%" 2>nul
if exist "%BK%\" exit /b 0
echo    Couldn't make the backup folder "%BK%", so nothing here was changed.
set "RC=1"
exit /b 1

rem ---- Keep the newest 3 backups (only folders this installer named) --------------------------------
:prune
if not exist "%BKROOT%\" exit /b 0
for /f "skip=3 delims=" %%D in ('dir /b /ad /o-n "%BKROOT%\20??-??-??_*" 2^>nul') do rd /s /q "%BKROOT%\%%D" 2>nul
exit /b 0

rem ---- Is a file in use? (errorlevel 0: yes) ------------------------------------------------------
:in_use
if not exist "%~1" exit /b 1
2>nul (>>"%~1" (call )) && exit /b 1
exit /b 0

rem ---- Wait until none of these programs runs -------------------------------------------------------
:wait_closed
set "RUNNING="
for %%E in (%*) do tasklist /nh /fi "imagename eq %%~E" 2>nul | find /i "%%~E" >nul && set "RUNNING=%%~E"
if not defined RUNNING exit /b 0
echo.
echo  %RUNNING% is running. Close the game first: its files can't be replaced while it runs.
if defined YES set "RC=1" & exit /b 1
echo  Close it, then press a key here to go on (or close this window to stop).
pause >nul
goto wait_closed
