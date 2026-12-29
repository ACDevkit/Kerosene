# Run in the opt-in radio build only. A matching local copy also works offline.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$deps = Join-Path $root 'build\deps'
$header = Join-Path $deps 'miniaudio.h'
$expected = '6B376C7FBB1352BA1E0E432AB66069B335EA9405E45CB6C30B97EF0F3C9C3E0E'
if (-not (Test-Path -LiteralPath $header -PathType Leaf)) {
    New-Item -ItemType Directory -Force -Path $deps | Out-Null
    $download = Join-Path $deps 'miniaudio.h.part'
    Invoke-WebRequest -UseBasicParsing -Uri 'https://raw.githubusercontent.com/mackron/miniaudio/0.11.26/miniaudio.h' -OutFile $download
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $download).Hash -ne $expected) {
        throw 'Unexpected miniaudio download. See native-radio/README.md.'
    }
    Move-Item -LiteralPath $download -Destination $header
}
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $header).Hash -ne $expected) {
    throw 'Unexpected build/deps/miniaudio.h. See native-radio/README.md.'
}
