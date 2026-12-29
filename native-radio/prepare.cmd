@echo off
setlocal
rem Opt-in AGPL-3.0-only build. Run from build.bat in the repository root.
echo Building native KERO Radio. See native-radio\LICENSE and native-radio\SOURCES.md.
powershell.exe -NoProfile -File native-radio\Get-Decoder.ps1
if errorlevel 1 exit /b 1
cargo run --locked --release --manifest-path native-radio\logo-builder\Cargo.toml --target-dir build\radio-tools
if errorlevel 1 exit /b 1
rustc.exe --edition=2024 --crate-type=staticlib --crate-name kero_radio --emit=link -C opt-level=2 -C target-feature=+crt-static -C panic=abort native-radio\src\lib.rs -o build\kero_radio.lib
if errorlevel 1 exit /b 1
exit /b 0
