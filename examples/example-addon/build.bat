@echo off
rem Builds ExampleAddon.asi. Run it from a "x64 Native Tools Command Prompt for VS" (it needs cl).
rem Then copy ExampleAddon.asi next to Kerosene.asi in the mods folder.
setlocal
cd /d "%~dp0"
where cl >nul 2>&1 || (echo cl not found: open the x64 Native Tools Command Prompt for VS first & exit /b 1)
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /I..\..\include example_addon.cpp /Fe:ExampleAddon.asi /link /NOLOGO
if errorlevel 1 exit /b 1
del example_addon.obj ExampleAddon.exp ExampleAddon.lib 2>nul
echo Built ExampleAddon.asi
