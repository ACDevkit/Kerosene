use std::ffi::{CString, c_char, c_void};
use std::sync::Mutex;
use std::sync::atomic::{AtomicBool, Ordering};

use super::memory::function;
use crate::vicehook;

type GetGameUi = extern "system" fn(*mut c_void, u32) -> i32;
type TextSet = extern "system" fn(u64, u32, *const c_char) -> i32;
type TextClear = extern "system" fn(u64, u32) -> i32;

struct GameUi {
    ctx: u64,
    set: u64,
    clear: u64,
}

const MODULE: &str = "vise_core.dll";
const GET_GAME_UI: &[u8] = b"vise_core_get_gameui_api\0";
const TABLE_SIZE: usize = 632;
const AVAILABLE: usize = 8;
const CTX: usize = 16;
const TEXT_SET: usize = 616;
const TEXT_CLEAR: usize = 624;
const TEXT_MAX: usize = 255;
const OK: i32 = 0;

static LABELS: Mutex<Labels> = Mutex::new(Labels::new());
static CLOSED: AtomicBool = AtomicBool::new(false);
static SAID: AtomicBool = AtomicBool::new(false);
static MISSED: AtomicBool = AtomicBool::new(false);

// Both callbacks null preserve the VISE provider. SDK callbacks are passed
// by the owning plugin, never imported from an arbitrary module here.
#[unsafe(no_mangle)]
pub extern "C" fn kr_configure_labels(set: Option<SdkSet>, clear: Option<SdkClear>) -> i32 {
    let Ok(mut state) = LABELS.try_lock() else {
        return 0;
    };
    if !state.configure(set, clear) {
        return 0;
    }
    CLOSED.store(false, Ordering::Release);
    1
}

fn with_labels(run: impl FnOnce(&mut Labels) -> bool) -> bool {
    if CLOSED.load(Ordering::Acquire) {
        return false;
    }
    let Ok(mut guard) = LABELS.try_lock() else {
        return false;
    };
    let result = !CLOSED.load(Ordering::Acquire) && run(&mut guard);
    drop(guard);
    // Unload must not wait for a callback invoking the SDK on another thread.
    // The operation that owned the store performs deferred cleanup if needed.
    if CLOSED.load(Ordering::Acquire) {
        take_and_clear();
        return false;
    }
    result
}

pub fn set_text(hash: u32, text: &str) -> bool {
    with_labels(|state| state.name(hash, text))
}

pub fn set_song(id: u32, keys: [u32; 2], texts: [&str; 2], protected: [u32; 2]) -> bool {
    with_labels(|state| state.song(id, keys, texts, protected))
}

pub fn clear_texts() {
    CLOSED.store(true, Ordering::Release);
    take_and_clear();
}

fn take_and_clear() {
    let Ok(mut guard) = LABELS.try_lock() else {
        return;
    };
    // Same-module configure cannot race old clears; every competing
    // operation uses try_lock, never waits for a provider callback.
    guard.clear();
}

fn game_ui() -> Option<GameUi> {
    let name: Vec<u16> = MODULE.encode_utf16().chain([0]).collect();
    let module = unsafe { GetModuleHandleW(name.as_ptr()) };
    if module.is_null() {
        return None;
    }
    let get = unsafe { GetProcAddress(module, GET_GAME_UI.as_ptr().cast()) };
    if get.is_null() {
        return None;
    }
    let get: GetGameUi = unsafe { std::mem::transmute(get) };
    let mut table = [0u8; TABLE_SIZE];
    if get(table.as_mut_ptr().cast(), TABLE_SIZE as u32) == 0 {
        return None;
    }
    let word = |at: usize| u32::from_le_bytes(table[at..at + 4].try_into().unwrap_or_default());
    let pointer = |at: usize| u64::from_le_bytes(table[at..at + 8].try_into().unwrap_or_default());
    if (word(0) as usize) < TABLE_SIZE || word(AVAILABLE) == 0 {
        return None;
    }
    let game_ui = GameUi {
        ctx: pointer(CTX),
        set: pointer(TEXT_SET),
        clear: pointer(TEXT_CLEAR),
    };
    (game_ui.ctx != 0 && game_ui.set != 0 && game_ui.clear != 0).then_some(game_ui)
}

fn clean(text: &str) -> String {
    let words: String = text
        .chars()
        .map(|c| if c.is_control() { ' ' } else { c })
        .collect();
    let words = &words[..words.floor_char_boundary(TEXT_MAX)];
    if words.is_empty() {
        " ".to_string()
    } else {
        words.to_string()
    }
}

#[link(name = "kernel32")]
unsafe extern "system" {
    fn GetModuleHandleW(name: *const u16) -> *mut c_void;
    fn GetProcAddress(module: *mut c_void, name: *const c_char) -> *mut c_void;
}

// SDK callback provider state and pair ownership (tested independently of game UI).
pub type SdkSet = extern "C" fn(u32, *const c_char) -> i32;
pub type SdkClear = extern "C" fn(u32);
#[derive(Clone, Copy)]
enum Provider {
    Vise,
    Sdk(SdkSet, SdkClear),
}
impl Provider {
    fn same(self, other: Self) -> bool {
        match (self, other) {
            (Self::Vise, Self::Vise) => true,
            (Self::Sdk(a, b), Self::Sdk(c, d)) => {
                std::ptr::fn_addr_eq(a, c) && std::ptr::fn_addr_eq(b, d)
            }
            _ => false,
        }
    }
    fn set(self, hash: u32, text: &str) -> bool {
        let Ok(words) = CString::new(clean(text)) else {
            return false;
        };
        let ok = match self {
            Self::Sdk(set, _) => set(hash, words.as_ptr()) != 0,
            Self::Vise => {
                let Some(ui) = game_ui() else {
                    if !MISSED.swap(true, Ordering::SeqCst) {
                        vicehook::log(
                            "VISE 0.7.1 or later is not loaded yet: no station names nor songs on the wheel until it is",
                        );
                    }
                    return false;
                };
                let set: TextSet = function(ui.set);
                set(ui.ctx, hash, words.as_ptr()) == OK
            }
        };
        if ok && !SAID.swap(true, Ordering::SeqCst) {
            vicehook::log(match self {
                Self::Vise => "station names and songs go through VISE",
                Self::Sdk(..) => "station names and songs go through ViceHook text labels",
            });
        }
        ok
    }
    fn clear(self, hash: u32) -> bool {
        match self {
            Self::Sdk(_, clear) => {
                clear(hash);
                true
            }
            Self::Vise => {
                let Some(ui) = game_ui() else {
                    return false;
                };
                let clear: TextClear = function(ui.clear);
                clear(ui.ctx, hash) == OK
            }
        }
    }
}
// Even the oldest supported SDK has a 256-label shared pool. Use at most
// 96 song labels (48 pairs including the blank pair) and eight station names.
const MAX_PAIRS: usize = 48;
const MAX_NAMES: usize = 8;
struct Pair {
    id: u32,
    keys: [u32; 2],
    owned: [bool; 2],
}
impl Pair {
    fn clear(&mut self, provider: Provider) -> bool {
        for (key, owned) in self.keys.into_iter().zip(&mut self.owned) {
            if *owned && provider.clear(key) {
                *owned = false;
            }
        }
        !self.owned.iter().any(|v| *v)
    }
}
struct Labels {
    provider: Provider,
    names: Vec<u32>,
    songs: Vec<Pair>,
}
impl Labels {
    const fn new() -> Self {
        Self {
            provider: Provider::Vise,
            names: Vec::new(),
            songs: Vec::new(),
        }
    }
    fn configure(&mut self, set: Option<SdkSet>, clear: Option<SdkClear>) -> bool {
        let next = match (set, clear) {
            (Some(a), Some(b)) => Provider::Sdk(a, b),
            (None, None) => Provider::Vise,
            _ => return false,
        };
        if (!self.names.is_empty() || !self.songs.is_empty()) && !self.provider.same(next) {
            return false;
        }
        self.provider = next;
        true
    }
    fn name(&mut self, hash: u32, text: &str) -> bool {
        if hash == 0 || self.songs.iter().any(|pair| pair.keys.contains(&hash)) {
            return false;
        }
        let known = self.names.contains(&hash);
        if !known && self.names.len() >= MAX_NAMES {
            return false;
        }
        if !self.provider.set(hash, text) {
            return false;
        }
        if !known {
            self.names.push(hash);
        }
        true
    }
    fn reclaim(&mut self, protected: [u32; 2], target: u32) -> bool {
        let Some(at) = self
            .songs
            .iter()
            .position(|pair| pair.id != target && !protected.contains(&pair.id))
        else {
            return false;
        };
        if !self.songs[at].clear(self.provider) {
            return false;
        }
        self.songs.remove(at);
        true
    }
    fn song(&mut self, id: u32, keys: [u32; 2], texts: [&str; 2], protected: [u32; 2]) -> bool {
        if keys[0] == 0
            || keys[1] == 0
            || keys[0] == keys[1]
            || self.names.iter().any(|key| keys.contains(key))
        {
            return false;
        }
        if self
            .songs
            .iter()
            .any(|pair| pair.id != id && pair.keys.iter().any(|key| keys.contains(key)))
        {
            return false;
        }
        let mut pair = if let Some(at) = self.songs.iter().position(|pair| pair.id == id) {
            if self.songs[at].keys != keys {
                return false;
            }
            self.songs.remove(at)
        } else {
            if self.songs.len() >= MAX_PAIRS {
                // Neither the game-applied ID nor the queued desired ID may
                // be evicted even if one transition was not yet rendered.
                if !self.reclaim(protected, id) {
                    return false;
                }
            }
            Pair {
                id,
                keys,
                owned: [false; 2],
            }
        };
        let mut ok = true;
        for (at, text) in texts.into_iter().enumerate() {
            if !self.provider.set(keys[at], text) {
                ok = false;
                break;
            }
            pair.owned[at] = true;
        }
        // Partial success remains owned and will be retried on the next
        // publication, or released on eviction/shutdown. Touch moves to MRU.
        if pair.owned.iter().any(|v| *v) {
            self.songs.push(pair);
        }
        // The entire SDK pool is shared; another plugin can use the space
        // remaining below our cap. Keep the failed pair for retry and free
        // one old unprotected pair, without guessing why a setter refused.
        if !ok {
            self.reclaim(protected, id);
        }
        ok
    }
    fn clear(&mut self) {
        for key in self.names.drain(..) {
            self.provider.clear(key);
        }
        for pair in &mut self.songs {
            pair.clear(self.provider);
        }
        self.songs.clear();
    }
}
#[cfg(test)]
mod tests {
    use super::*;

    use std::{
        cell::{Cell, RefCell},
        collections::{BTreeMap, BTreeSet},
        ffi::CStr,
    };
    thread_local! {
        static ACTIVE: RefCell<BTreeMap<u32,String>> = const { RefCell::new(BTreeMap::new()) };
        static CLEARED: RefCell<BTreeSet<u32>> = const { RefCell::new(BTreeSet::new()) };
        static REJECT: Cell<u32> = const { Cell::new(0) };
        static QUOTA: Cell<usize> = const { Cell::new(usize::MAX) };
    }
    extern "C" fn sdk_set(key: u32, text: *const c_char) -> i32 {
        if REJECT.get() == key
            || ACTIVE.with(|a| {
                let a = a.borrow();
                !a.contains_key(&key) && a.len() >= QUOTA.get()
            })
        {
            return 0;
        }
        let value = unsafe { CStr::from_ptr(text) }.to_str().unwrap().to_owned();
        ACTIVE.with(|a| {
            a.borrow_mut().insert(key, value);
        });
        1
    }
    extern "C" fn sdk_clear(key: u32) {
        ACTIVE.with(|a| {
            assert!(
                a.borrow_mut().remove(&key).is_some(),
                "only clear owned successful keys"
            );
        });
        CLEARED.with(|c| {
            c.borrow_mut().insert(key);
        });
    }
    fn setup() -> Labels {
        ACTIVE.with(|a| a.borrow_mut().clear());
        CLEARED.with(|a| a.borrow_mut().clear());
        REJECT.set(0);
        QUOTA.set(usize::MAX);
        let mut labels = Labels::new();
        assert!(labels.configure(Some(sdk_set), Some(sdk_clear)));
        labels
    }
    fn keys(id: u32) -> [u32; 2] {
        [100 + id * 2, 101 + id * 2]
    }
    #[test]
    fn generic_provider_bounds_owned_labels_and_keeps_applied_and_queued() {
        let mut labels = setup();
        assert!(labels.name(77, "KERO Radio"));
        for n in 1..2200 {
            assert!(labels.song(n, keys(n), ["title", "artist"], [1, 2]));
            ACTIVE.with(|a| assert!(a.borrow().len() <= 97));
        }
        ACTIVE.with(|a| {
            let a = a.borrow();
            assert!(
                a.len() <= 97,
                "shared SDK quota must never be filled by the playlist"
            );
            for k in keys(1).into_iter().chain(keys(2)) {
                assert!(a.contains_key(&k));
            }
            assert!(a.contains_key(&77));
        });
        CLEARED.with(|c| {
            let c = c.borrow();
            for k in keys(1).into_iter().chain(keys(2)) {
                assert!(!c.contains(&k));
            }
        });
        labels.clear();
        ACTIVE.with(|a| assert!(a.borrow().is_empty()));
    }
    #[test]
    fn partial_setter_failure_is_retried_and_only_owned_keys_are_cleared() {
        let mut labels = setup();
        REJECT.set(keys(7)[1]);
        assert!(!labels.song(7, keys(7), ["a", "b"], [0, 0]));
        ACTIVE.with(|a| assert_eq!(a.borrow().len(), 1));
        assert!(
            !labels.configure(None, None),
            "live ownership must not change provider"
        );
        REJECT.set(0);
        assert!(labels.song(7, keys(7), ["a", "b"], [0, 0]));
        ACTIVE.with(|a| assert_eq!(a.borrow().len(), 2));
        REJECT.set(keys(8)[1]);
        assert!(!labels.song(8, keys(8), ["new", "other"], [7, 7]));
        labels.clear();
        ACTIVE.with(|a| assert!(a.borrow().is_empty()));
        assert!(labels.configure(None, None));
        assert!(!labels.configure(Some(sdk_set), None));
    }
    #[test]
    fn other_plugins_can_exhaust_shared_quota_and_our_stale_pair_is_reclaimed() {
        let mut labels = setup();
        QUOTA.set(4);
        assert!(labels.song(1, keys(1), ["current", "artist"], [0, 0]));
        assert!(labels.song(2, keys(2), ["old", "artist"], [1, 1]));
        assert!(!labels.song(3, keys(3), ["new", "artist"], [1, 1]));
        assert!(
            labels.song(3, keys(3), ["new", "artist"], [1, 1]),
            "reclaim stale pair for the next retry"
        );
        ACTIVE.with(|a| {
            let a = a.borrow();
            for k in keys(1).into_iter().chain(keys(3)) {
                assert!(a.contains_key(&k));
            }
            for k in keys(2) {
                assert!(!a.contains_key(&k));
            }
        });
        labels.clear();
    }
    #[test]
    fn words_for_vise_are_never_empty_nor_too_long_nor_hold_control_characters() {
        assert_eq!(clean(""), " ");
        assert_eq!(clean("A\tB"), "A B");
        assert_eq!(clean(&"\u{e9}".repeat(200)).len(), 254);
    }
}
