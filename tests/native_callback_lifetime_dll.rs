#![allow(dead_code)]
// Test DLL using the exact production callback gate and module reaper.
#[path = "../native-radio/src/larp/memory.rs"]
mod memory;
#[path = "../native-radio/src/larp/callback.rs"]
mod callback;
#[path = "../native-radio/src/larp/block.rs"]
mod block;
#[path = "../native-radio/src/larp/titles.rs"]
mod titles;
type Signature = (u64, [u8; 8]);
mod vicehook { pub fn log(_: &str) {} }
use std::sync::OnceLock;
use std::sync::atomic::{AtomicU32, AtomicU64, Ordering};
static GATE: OnceLock<callback::Gate> = OnceLock::new();
static ENTERED: AtomicU64 = AtomicU64::new(0);
static RELEASE: AtomicU64 = AtomicU64::new(0);
extern "system" fn active(arg: u64) -> i32 {
    let entered = unsafe { &*(ENTERED.load(Ordering::Acquire) as *const AtomicU32) };
    let release = unsafe { &*(RELEASE.load(Ordering::Acquire) as *const AtomicU32) };
    entered.store(1, Ordering::SeqCst);
    while release.load(Ordering::SeqCst) == 0 { std::thread::yield_now(); }
    arg as i32 + 20
}
#[unsafe(no_mangle)]
pub extern "system" fn test_start(original: u64, entered: u64, release: u64) -> u64 {
    ENTERED.store(entered, Ordering::Release);
    RELEASE.store(release, Ordering::Release);
    let Some(gate) = callback::Gate::new(original, active as *const () as u64) else { return 0; };
    if !callback::retain([gate; 3]) { return 0; }
    GATE.set(gate).ok().map_or(0, |_| gate.entry())
}
#[unsafe(no_mangle)]
pub extern "system" fn test_stop() {
    if let Some(gate) = GATE.get() { gate.close(); }
    callback::release_when_idle();
}

// The host stands in for the game's title allocator. This uses the production
// install and active-clear code, then leaves only the cached process gate.
static TITLE_ORIGINAL: AtomicU64 = AtomicU64::new(0);
extern "system" fn title_active(deck: u64) -> i32 {
    let original: extern "system" fn(u64)->i32 =
        memory::function(TITLE_ORIGINAL.load(Ordering::Acquire));
    original(deck)
}
#[unsafe(no_mangle)]
pub extern "system" fn test_title_start(station: u64, alloc: u64, free: u64, original: u64) -> u64 {
    let alloc: extern "system" fn(u32,u64)->u64 = memory::function(alloc);
    let free: extern "system" fn(u64) = memory::function(free);
    if !titles::install(station, 123, |align, bytes| alloc(align, bytes), |p| free(p)) { return 0; }
    let Some(wrapper) = callback::guarded_clear(original, titles::CLEAR_OFFSET) else { return 0; };
    TITLE_ORIGINAL.store(wrapper, Ordering::Release);
    let Some(gate) = callback::Gate::new(wrapper, title_active as *const () as u64) else { return 0; };
    if !callback::retain([gate; 3]) { return 0; }
    GATE.set(gate).ok().map_or(0, |_| gate.entry())
}
