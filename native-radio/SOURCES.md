# Native KERO Radio source notes

This directory contains an optional Windows backend. The Rust backend and logo
tool include code adapted from **ViceRadio 2.3.0 by EmberReD**, licensed under
[AGPL-3.0-only](LICENSE). The adaptations in this directory are distributed
under the same license. Modified 2026-12-29.

* [ViceRadio v2.3.0](https://git.gtahub.st/EmberReD/viceradio/src/tag/v2.3.0)
  at `596768dd98d2509bea7cb38baf3eea7ffa7902b3` supplies the original
  `src/larp` code and the encoder in `logo-builder/src/logo.rs`.
  This version provides a C ABI, a separate station namespace, one local
  stereo source, queued diagnostics and lazy title/artist IDs. It omits
  ViceRadio's standalone player, sharing and menus. The optional KERO
  Play action also adapts the script-priority request helpers from
  `src/larp/tune.rs`, limited to its one registered station. The build tool
  uses the existing Kerosene art and writes the texture pool to the build directory.
* [Kerosene](../LICENSE) and [the station image](../art/kero-radio-icon.png)
  come from ACDevkit and contributors. The default Kerosene build does not
  link this backend. See also the [ViceHook SDK license](../sdk/vicehook/LICENSE).
* [miniaudio 0.11.26](https://github.com/mackron/miniaudio/releases/tag/0.11.26)
  by David Reid provides the file decoder and sample conversion functions.
  The pinned header contains its own license and attribution.

Treat the optional combined binary as AGPL-3.0-only. Keep the corresponding
sources, build scripts and notices available with any distribution. The
existing Kerosene source retains its MIT notice. No game, launcher or VISE
binaries are included.
