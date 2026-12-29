@echo off
setlocal EnableExtensions
cd /d "%~dp0.."
set "KERO_DECODER=build\deps\miniaudio.h"
set "KERO_SHA=6B376C7FBB1352BA1E0E432AB66069B335EA9405E45CB6C30B97EF0F3C9C3E0E"
set "PSModulePath=%SystemRoot%\System32\WindowsPowerShell\v1.0\Modules"
powershell.exe -NoProfile -NonInteractive -Command ^
  "$ErrorActionPreference='Stop'; $header=$env:KERO_DECODER; $sha=$env:KERO_SHA;" ^
  "if (!(Test-Path -LiteralPath $header -PathType Leaf)) {" ^
  "  New-Item -ItemType Directory -Force -Path (Split-Path -Parent $header) | Out-Null;" ^
  "  $tmp=$header+'.'+[guid]::NewGuid().ToString('N');" ^
  "  try { Invoke-WebRequest -UseBasicParsing -Uri 'https://raw.githubusercontent.com/mackron/miniaudio/0.11.26/miniaudio.h' -OutFile $tmp;" ^
  "    if ((Get-FileHash -LiteralPath $tmp -Algorithm SHA256).Hash -ne $sha) { throw 'Unexpected miniaudio download' };" ^
  "    Move-Item -LiteralPath $tmp -Destination $header" ^
  "  } finally { if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp } }" ^
  "}; if ((Get-FileHash -LiteralPath $header -Algorithm SHA256).Hash -ne $sha) { throw 'Unexpected cached miniaudio header' }"
if errorlevel 1 (
  echo Cannot prepare miniaudio 0.11.26. See native-radio/README.md.
  exit /b 1
)
exit /b 0
