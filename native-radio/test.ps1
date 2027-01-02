$ErrorActionPreference="Stop"
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
if(-not (Test-Path -LiteralPath '.\build')){New-Item -ItemType Directory -Path '.\build' | Out-Null}
# Test the production downloader under Restricted without changing machine or user policy.
$oldPolicy=$env:PSExecutionPolicyPreference
try {
    $env:PSExecutionPolicyPreference='Restricted'
    & .\native-radio\Get-Decoder.cmd
    if($LASTEXITCODE -ne 0){throw 'Decoder setup failed under Restricted'}
} finally { $env:PSExecutionPolicyPreference=$oldPolicy }
$testRoot=Join-Path $PWD 'build\air-fixtures'
if(-not (Test-Path -LiteralPath $testRoot)){New-Item -ItemType Directory -Path $testRoot | Out-Null}
# Artificial steps at known sample levels, with no external media.
function Write-KeroFixture([string]$name,[int]$tenths,[int]$level){
    $path=Join-Path $testRoot $name
    $writer=New-Object System.IO.BinaryWriter([IO.File]::Open($path,[IO.FileMode]::Create))
    try {
        $size=19200*$tenths
        $writer.Write([Text.Encoding]::ASCII.GetBytes('RIFF'))
        $writer.Write([int]($size+36))
        $writer.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt '))
        $writer.Write([int]16)
        $writer.Write([int16]1)
        $writer.Write([int16]2)
        $writer.Write([int]48000)
        $writer.Write([int]192000)
        $writer.Write([int16]4)
        $writer.Write([int16]16)
        $writer.Write([Text.Encoding]::ASCII.GetBytes('data'))
        $writer.Write([int]$size)
        for($i=0;$i -lt $tenths;$i++){
            $pair=[BitConverter]::GetBytes([int16]($level+5*$i))
            $writer.Write([byte[]]($pair*9600))
        }
    } finally { $writer.Dispose() }
}
Write-KeroFixture a.wav 24 1200
Write-KeroFixture b.wav 15 -3600
Write-KeroFixture c.wav 41 6700
rustc.exe --edition=2024 --test --crate-name kero_radio -C target-feature=+crt-static native-radio\src\lib.rs -o build\kr_radio_test.exe
if ($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
& .\build\kr_radio_test.exe
if ($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
cl.exe /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /Brepro /DKERO_NATIVE_RADIO /D_CRT_SECURE_NO_WARNINGS /Isrc /Ibuild /W3 /c src\kero_codec.cpp /Fobuild\kero_codec.obj
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
cl.exe /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /Brepro /DKERO_NATIVE_RADIO /D_CRT_SECURE_NO_WARNINGS /Isrc /W4 /WX /c src\kero_air.cpp /Fobuild\kero_air.obj
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
cl.exe /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /Isrc /W4 /WX tests\native_air_test.cpp build\kero_air.obj build\kero_codec.obj /Fobuild\native_air_test.obj /Febuild\native_air_test.exe
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
& .\build\native_air_test.exe $testRoot
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
foreach ($test in @('native_air_boundary_test','native_air_stop_test','native_air_edit_test','native_air_fast_test','native_air_unavailable_test')) {
    cl.exe /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /Isrc /W4 /WX "tests\$test.cpp" build\kero_air.obj "/Fobuild\$test.obj" "/Febuild\$test.exe"
    if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
    if($test -eq 'native_air_edit_test') {
        foreach($scenario in @('announce','decode')) {
            & ".\build\$test.exe" $scenario
            if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
        }
    } else {
        & ".\build\$test.exe"
        if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
    }
}
$tagRoot=Join-Path $PWD 'build\metadata-fixtures'
python tests\native_metadata_fixtures.py $tagRoot
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
cl.exe /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /Isrc /W4 /WX tests\native_metadata_test.cpp build\kero_air.obj build\kero_codec.obj /Fobuild\native_metadata_test.obj /Febuild\native_metadata_test.exe
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
& .\build\native_metadata_test.exe $tagRoot
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
python tests\native_unload_contract_test.py
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
rustc.exe --edition=2024 --crate-type=cdylib -C target-feature=+crt-static tests\native_callback_lifetime_dll.rs -o build\native_callback_lifetime_dll.dll
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
cl.exe /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /DKERO_NATIVE_RADIO /Isrc /LD tests\native_air_lifetime_dll.cpp build\kero_air.obj /Fobuild\native_air_lifetime_dll.obj /Febuild\native_air_lifetime_dll.dll
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
cl.exe /nologo /std:c++17 /EHsc /O2 /MT /utf-8 tests\native_lifetime_test.cpp /Fobuild\native_lifetime_test.obj /Febuild\native_lifetime_test.exe
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
& .\build\native_lifetime_test.exe
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
cl.exe /nologo /std:c++17 /EHsc /O1 /MT /utf-8 /Isrc /Isdk\vicehook\inc /Iinclude /W3 /D_CRT_SECURE_NO_WARNINGS tests\native_track_test.cpp /Fobuild\native_track_test.obj /Febuild\native_track_test.exe /link user32.lib
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
& .\build\native_track_test.exe
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}

# Both the optional and regular path must keep station ownership and tuning.
foreach ($test in @('kero_backend_test','kero_play_test','kero_gain_test')) {
    cl.exe /nologo /std:c++17 /EHsc /O2 /MT /utf-8 /Isrc /W4 /WX "tests\$test.cpp" "/Fobuild\$test.obj" "/Febuild\$test.exe"
    if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
    & ".\build\$test.exe"
    if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
}

# The real addon API and undo code, against a bridge that cannot identify native KERO.
cl.exe /nologo /std:c++17 /EHsc /MT /utf-8 /W4 /WX /wd4324 /D_CRT_SECURE_NO_WARNINGS /Isrc /Iinclude /Isdk\vicehook\inc tests\native_addon_current_test.cpp /Fobuild\native_addon_current_test.obj /Febuild\native_addon_current_test.exe /link user32.lib
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
& .\build\native_addon_current_test.exe
if($LASTEXITCODE -ne 0){exit $LASTEXITCODE}
