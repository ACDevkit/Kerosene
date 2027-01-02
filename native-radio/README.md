# Native KERO Radio (optional build)

This optional Windows x64 build uses the game's radio mixer and wheel for
KERO. It targets game build 1794606036 (1.0.2.1). The regular `build.bat`
path requires no Rust toolchain or extra decoder. See [source and license
notes](SOURCES.md) before distributing the optional build.
VISE is not required. The opt-in binary selects the native path when the
exact game build, game-function signatures, player radio and text APIs are
supported. On VISE it uses the existing game UI text provider (VISE 0.7.1
or later); on an original ViceHook or compatible client it uses the SDK's
`textLabelSet`/`textLabelClear` calls. Use a current loader for this game
build. Native playback, wheel, metadata and tuning have been exercised in
Vodka Continued 1.1.5 with both VISE 1.2.5 and original ViceHook 0.38.1.
Other loader/game combinations still need their own compatibility check.

## Build and try it

1. Start with the [standard MSVC prerequisites](../docs/DEVELOPING.md).
   Install a stable Rust toolchain with the Windows x64 MSVC target and
   edition 2024 support. The logo tool uses Cargo with a committed lockfile.
2. Run `build.bat radio` in the repository root. This builds the logo from
   [the existing KERO artwork](../art/kero-radio-icon.png) and links the Rust
   backend into `build\Kerosene.asi`. The resource name `kero_radio_r3.ttpf`
   keeps the local test builds compatible.
3. With the game closed, keep a backup of the regular plugin. Install the
   resulting ASI and Kerosene data as usual. Put `build\kero_radio_r3.ttpf`
   in the Kerosene data folder beside `settings.ini`. Keep your local files
   in its `radio` subfolder. Only one Kerosene ASI should be installed.
4. Enable KERO Radio and tune to it in a vehicle. Turn Shuffle off for
   case-insensitive filename order. Changing the option keeps the current
   track. The KERO volume slider controls gain before the game mixes the
   signal. The native slider ranges from 0 to 200%: 100% is calibrated to
   47.5% of the earlier uncalibrated PCM amplitude, and 200% is twice the
   earlier unity level. Above unity the game mixer supplies up to +6 dB;
   PCM itself stays within its signed sample range. Actual output can still
   depend on the mixer and other game sounds. The standard build retains its
   0-100% legacy range.

The decoder setup uses inline PowerShell commands, so it does not require
changing the Windows script execution policy. On the first build,
`Get-Decoder.cmd` downloads miniaudio 0.11.26 to
`build\deps\miniaudio.h` and verifies SHA-256
`6B376C7FBB1352BA1E0E432AB66069B335EA9405E45CB6C30B97EF0F3C9C3E0E`.
For offline use, place that header there and cache the locked Cargo
dependencies and normal SafetyHook archive first.

## Behaviour and limits

* The station has a monotonic clock while enabled with a playable playlist.
  Fast tuning is enabled by default on the optional native backend: its single
  decoder keeps a bounded rolling PCM buffer (two seconds total, roughly
  0.75–1 second ahead) while the station is enabled. No audio is sent to the
  game while untuned or muted. Returning to KERO can use already-prepared
  live PCM instead of reopening/seeking a file. The actual first audible
  frame still depends on game receiver detection and the mixer.
  Disable **Fast tuning** to select economy mode: leaving the car, turning
  the receiver off or selecting another station releases the decoder, and on
  return it seeks to the current live position. In either mode disabling
  KERO itself ends the programme and closes the decoder. It does not persist
  across game launches.
* Disabling the station signals its worker and immediately mutes the feed;
  decoder cleanup occurs off the script thread. The mixer receives only complete
  contiguous PCM blocks; when input isn't ready, it isn't filled with synthetic
  startup silence. Receiver, volume and playlist transitions invalidate queued
  ring PCM at the next native callback, without waiting for decoder I/O. Plugin reload closes the
  native callback gates before restoring game methods, retaining the old ASI
  only until the outstanding decoder and admitted callbacks have completed.
  A cached game callback after reload forwards to the original game method.
  Radio title arrays use the game's own allocator and are released by stock
  deck cleanup, even when the station remains in use after reload. The
  permanent clear thunk also coordinates with title writes in subsequent
  plugin generations; the script queues metadata in permanent station storage
  rather than writing into a potentially freed deck array. Restart the game
  fully when replacing an older optional-radio build.
* MP3 and FLAC lengths come from file headers. MP3s without an index may
  require scanning compressed frames. Other formats rely on Windows Media
  Foundation for duration information. Missing codecs and malformed files
  can leave a track unavailable.
* The wheel shows embedded title and artist, using filenames such as
  `Artist - 03. Title.flac` as a fallback for missing fields. Embedded title
  and artist tags take priority when available from Windows' installed audio
  property handlers (including MP3 and FLAC). Tags are read on the programme
  worker, even when nobody is listening, and accompany the exact track slot.
  Files without tags or a separator have a title only. No overlay is involved.
  The game's Latin/Cyrillic font library lacks CJK glyphs. On known EFIGS
  game locales only, Chinese, Japanese and Korean characters in the displayed
  title or artist use the operating system's ICU romanization (`Any-Latin;
  Latin-ASCII`), loaded from System32 on the programme worker when needed.
  The UI only selects the prepared field, so it never waits on ICU. Mixed Latin and Cyrillic
  text stays intact. A reading can be approximate (especially Han characters
  in Japanese); unmapped glyphs are shown as Unicode codepoints instead of
  blank text. Native CJK and unknown locales retain the original fields.
  This is a display fallback, not a translation or a change to any audio file,
  game font, playlist, or file metadata.
* Only the built-in KERO station uses the native transport. Other stations
  keep their existing ViceHook path. Native selection checks the game build,
  signatures (including tuning and logo), and the loader capabilities before
  registration. On a preflight mismatch the optional binary uses the original
  standard implementation rather than guessing offsets. Once a transport is
  selected it does not switch behind the player's back or create a second
  station. The regular build remains unchanged and needs no added toolchain.
  The native wheel retains overallocated info tables when they have room, so
  another plugin's wheel buffer does not become stale.
* The native radio name and track labels use a bounded owned cache. Shared
  SDK label limits are respected; a failed write is retried and an active
  title is not retired ahead of the game callback.
* The **Play KERO Radio** action for the native station requests game
  script-priority tuning using its registered station pointer. The game's
  stock hash-based tuning native requires an original radio record and
  cannot select our dynamically constructed station. The direct path checks
  all eight function signatures, an enabled station still on the manager
  list, and a valid vehicle with audio. A refused request does not retry the
  hash native or affect non-native stations. If KERO already plays, the
  button is a no-op; an accepted request does not itself prove audible
  playback. The standard path and undo restoration retain ViceHook calls.

## Checks

From an x64 Visual Studio developer PowerShell in the repository root, run:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\native-radio\test.ps1
```

This sets the policy for the new PowerShell process only, so a locally
checked-out test script can run without changing the user or machine policy.
If Group Policy enforces a different execution policy, use a test
environment where local scripts are permitted.

The tests use artificial WAV samples, a mock text
publisher, Rust unit tests, deterministic fast/economy tuning, ring wrap, blocked/failed-decoder regressions and two
small DLLs that exercise actual Windows unload while callbacks are active.
Python 3 is used for the script-loop integration check. They require no game
or personal music.

In game, verify the station tile and both metadata lines, close the wheel
and check that the text disappears. Switch away and back within one song,
then stay away across a track boundary. Repeat with the receiver off and
with Shuffle changed mid-song. Check that the KERO slider and game mixer
both affect playback and that a second audio stream never starts. Compare
rapid and long retunes with Fast tuning on and off, mute/unmute and check
the receiver returns to the current programme rather than replaying old PCM. Hot-reload
while tuned, then tune away, switch the station off/on, and reload while
away; check title recovery, a single wheel tile and no late game crash.
