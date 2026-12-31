// Local integration for Kerosene. The native radio backend in larp/ is based
// on ViceRadio 2.3.0 by EmberReD, AGPL-3.0-only. See LICENSE and SOURCES.md.
// Kerosene owns the playlist, transport and volume. Do not mix a second copy.
mod larp;

use std::ffi::{CStr, c_char};
use std::path::PathBuf;
use std::sync::Mutex;
use std::time::{Duration, Instant};

mod vicehook {
    use std::collections::VecDeque;
    use std::sync::Mutex;
    pub static REPORTS: Mutex<VecDeque<String>> = Mutex::new(VecDeque::new());
    pub fn log(line: &str) {
        if let Ok(mut q) = REPORTS.try_lock() {
            if q.len() < 32 {
                q.push_back(line.to_owned());
            }
        }
    }
}
mod logo {
    use std::path::{Path, PathBuf};
    pub const LOGO: u64 = 0x9b95de898155f659;
    pub fn texture(key: u64) -> u64 {
        key
    }
    pub fn pool_name(folder: &Path, _: u64) -> PathBuf {
        folder.join("kero_radio_r3.ttpf")
    }
    pub fn has_pool(folder: &Path, key: u64) -> bool {
        pool_name(folder, key).is_file()
    }
}

#[derive(Default)]
struct Station {
    radio: larp::Radio,
    hash: u32,
    folder: PathBuf,
    enabled: bool,
    check: Option<Instant>,
    tuned: bool,
}
static STATION: Mutex<Option<Station>> = Mutex::new(None);
#[cfg(not(test))]
unsafe extern "C" {
    fn kr_fill_pcm(stream: u32, dst: *mut i16, count: usize, quantum: usize) -> usize;
    fn kr_pcm_epoch() -> u64;
}
#[cfg(not(test))]
fn live_pcm(_: u32, stream: u32, samples: &mut [i16]) -> usize {
    if samples.is_empty() { return 0; }
    unsafe { kr_fill_pcm(stream, samples.as_mut_ptr(), samples.len(), larp::MIXER_FRAMES) }
}
#[cfg(not(test))]
fn pcm_epoch() -> u64 { unsafe { kr_pcm_epoch() } }
#[cfg(test)]
fn live_pcm(_: u32, _: u32, _: &mut [i16]) -> usize { 0 }
#[cfg(test)]
fn pcm_epoch() -> u64 { 1 }
impl Station {
    fn set(&mut self, on: bool) {
        if self.enabled == on {
            return;
        }
        self.enabled = on;
        let entries = if on {
            vec![larp::Listing {
                hash: self.hash,
                name: "KERO Radio".to_string(),
                logo: Some(logo::LOGO),
            }]
        } else {
            Vec::new()
        };
        self.radio.show(entries);
        self.check = None;
    }
    fn pump(&mut self) -> bool {
        if self.enabled && self.radio.show_next_logo(&self.folder) {
            self.check = None;
        }
        if !self.radio.settled() && self.check.is_none_or(|t| t.elapsed() >= Duration::from_secs(1)) {
            self.check = Some(Instant::now());
            self.radio.settle();
        }
        if self.enabled { self.radio.apply_gain(self.hash); self.radio.publish_names(); }
        let listening = self.enabled && self.radio.tuned() == Some(self.hash);
        if listening != self.tuned {
            self.tuned = listening;
            vicehook::log(if listening { "game tuned in" } else { "game tuned out" });
        }
        self.radio.settled() || listening
    }
}
// No hooks, station allocation or publication during capability probing.
#[unsafe(no_mangle)]
pub extern "C" fn kr_probe(base: u64) -> i32 { i32::from(larp::probe(base)) }
#[unsafe(no_mangle)]
pub extern "C" fn kr_current() -> u32 {
    STATION.lock().ok().and_then(|guard| {
        let s = guard.as_ref()?;
        s.radio.tuned().filter(|hash| *hash == s.hash)
    }).unwrap_or(0)
}
// A car selection is not the global audible station. Only our known native
// block may fill an SDK's missing hash, including when its radio is off.
#[unsafe(no_mangle)]
pub extern "C" fn kr_selected(station: u64) -> u32 {
    STATION.lock().ok().and_then(|guard| {
        let s = guard.as_ref()?;
        larp::Radio::hash_at(station).filter(|hash| *hash == s.hash)
    }).unwrap_or(0)
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn kr_start(base: u64, hash: u32, folder: *const c_char) -> i32 {
    if base == 0 || hash == 0 || folder.is_null() {
        return 0;
    }
    let Ok(mut guard) = STATION.lock() else {
        return 0;
    };
    if guard.is_none() {
        let Ok(path) = (unsafe { CStr::from_ptr(folder) }).to_str() else {
            return 0;
        };
        if !larp::install(base, larp::Source { fill: live_pcm, epoch: pcm_epoch }) {
            return 0;
        }
        *guard = Some(Station {
            hash,
            folder: PathBuf::from(path),
            ..Station::default()
        });
    }
    let Some(s) = guard.as_mut() else {
        return 0;
    };
    if s.hash != hash {
        return 0;
    }
    s.set(true);
    let _ = s.pump();
    1
}
#[cfg(not(test))]
#[unsafe(no_mangle)]
pub extern "C" fn kr_tune(hash: u32, a: u64, b: u64, turn_on: Option<extern "C" fn(u64, u64)>) -> i32 {
    // Get the current registered station on the script thread; do not hold
    // STATION while a game function may call back into the backend.
    let station = STATION.lock().ok().and_then(|guard| {
        guard.as_ref().filter(|s| s.enabled && s.hash == hash)?.radio.tune_station(hash)
    });
    let Some(station) = station else {
        vicehook::log("native tuning refused: station not ready");
        return 0;
    };
    i32::from(larp::tune(station, [a, b], || {
        if let Some(power) = turn_on { power(a, b); }
    }))
}
// Store the desired boost while registration/clear is in flight, but only
// acknowledge it after the active mixer has applied it. The caller mutes PCM
// until acknowledgement; pump retries without re-registering.
#[unsafe(no_mangle)]
pub extern "C" fn kr_set_gain(mixer_db: f32) -> i32 {
    let Ok(mut guard) = STATION.try_lock() else { return 0; };
    let Some(s) = guard.as_mut() else { return 0; };
    if !s.radio.set_gain(mixer_db) { return 0; }
    i32::from(s.enabled && s.radio.apply_gain(s.hash))
}
#[unsafe(no_mangle)]
pub extern "C" fn kr_stop() {
    if let Ok(mut guard) = STATION.lock() {
        if let Some(s) = guard.as_mut() {
            let _ = s.radio.show_song(s.hash, " ", " ");
            s.set(false);
            let _ = s.pump();
        }
    }
}
#[unsafe(no_mangle)]
pub extern "C" fn kr_pump() -> i32 {
    let Ok(mut guard) = STATION.lock() else {
        return 0;
    };
    let Some(s) = guard.as_mut() else {
        return 0;
    };
    i32::from(s.pump() && s.enabled)
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn kr_song(title: *const c_char, artist: *const c_char) -> i32 {
    if title.is_null() || artist.is_null() {
        return 0;
    }
    let Ok(mut guard) = STATION.lock() else {
        return 0;
    };
    let Some(s) = guard.as_mut().filter(|s| s.enabled) else {
        return 0;
    };
    let t = unsafe { CStr::from_ptr(title) }.to_string_lossy();
    let a = unsafe { CStr::from_ptr(artist) }.to_string_lossy();
    i32::from(s.radio.show_song(s.hash, &t, &a))
}
#[unsafe(no_mangle)]
pub unsafe extern "C" fn kr_report(out: *mut u8, len: usize) -> i32 {
    if out.is_null() || len < 2 {
        return 0;
    }
    let Ok(mut q) = vicehook::REPORTS.try_lock() else {
        return 0;
    };
    let Some(s) = q.pop_front() else {
        return 0;
    };
    let n = s.len().min(len - 1);
    unsafe {
        std::ptr::copy_nonoverlapping(s.as_ptr(), out, n);
        *out.add(n) = 0;
    }
    1
}
#[unsafe(no_mangle)]
pub extern "C" fn kr_shutdown() {
    // Close admission before restoring the vtable. Only the script thread
    // uses STATION; never wait in ViceHook's unload handler.
    larp::close_callbacks();
    if let Ok(mut guard) = STATION.try_lock() {
        if let Some(s) = guard.take() {
            s.radio.leave();
        }
    }
    larp::uninstall();
}

#[cfg(test)]
mod gain_command_tests {
    use super::*;

    #[test]
    fn mixer_gain_command_rejects_pending_writes_until_a_deck_is_available() {
        // Model the real registration/clear gap: the plugin has a requested
        // station and a valid gain, but the game has no registered deck yet.
        let mut station = Station { hash: 0xFEED_CAFE, ..Station::default() };
        station.set(true);
        *STATION.lock().unwrap() = Some(station);
        let first = kr_set_gain(6.0206);
        let retry = kr_set_gain(6.0206);
        STATION.lock().unwrap().as_mut().unwrap().set(false);
        let disabled = kr_set_gain(0.0);
        *STATION.lock().unwrap() = None;

        // C++ may only switch the PCM scale after this acknowledgement.
        assert_eq!(first, 0, "storing a pending boost is not an applied mixer write");
        assert_eq!(retry, 0, "the same pending request must not be acknowledged early");
        assert_eq!(disabled, 0, "a disabled station has no live mixer to acknowledge");
    }
}
