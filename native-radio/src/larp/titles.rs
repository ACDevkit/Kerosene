//! Title-array ownership. The game's deck clear, destructor and setup all
//! release the array at +0xc0 using the game's own allocator. The embedded
//! title in our permanent station block is only a cache, never that pointer.
//!
//! The game's original title setup (0x11b0dcd) passes alignment 4 and eight
//! bytes per record to 0x4d9c140; its clear (0x245b04b) releases through
//! 0x4d9c130. Use these same thunks from the game script fiber that already
//! invokes the original deck constructor/setup. A closed callback gate or a
//! restored vtable can then use stock clear without knowing about this ASI.
use super::{Signature, block, memory::{game, read, write, write_all}};
use std::sync::{Mutex, MutexGuard};

const ALLOC: u64 = 0x04D9_C140;
const RELEASE: u64 = 0x04D9_C130;
pub const KNOWN: [Signature; 5] = [
    (ALLOC, [0x48, 0x89, 0xc8, 0x48, 0x89, 0xd1, 0x48, 0x89]),
    (RELEASE, [0xe9, 0x1b, 0, 0, 0, 0xcc, 0xcc, 0xcc]),
    (0x3a10, [0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec]),
    (0x3ab0, [0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x30, 0x48]),
    (0x11b0dcd, [0xe8, 0x6e, 0xb3, 0xbe, 0x03, 0x44, 0x8b, 0x86]),
];
type Allocate = extern "system" fn(u32, u64) -> u64;
type Release = extern "system" fn(u64);
const SLOT: u64 = 0xb8;
pub const ID: u64 = 4;
#[repr(C)]
#[derive(Clone, Copy, Default)]
struct Slot {
    capacity: u32,
    count: u32,
    data: u64,
}
impl Slot {
    fn usable(self, station: u64) -> bool {
        self.capacity >= 1 && self.count == 1 && self.data != 0 && self.data != station + block::TITLES
    }
}
fn slot(station: u64) -> Option<Slot> {
    read(station + block::DECK + SLOT)
}

// The script fiber owns registration and metadata. The native clear callback
// may run on another game thread. Serialize the short memory operations with
// that callback; never wait on the script fiber for an in-progress clear.
// Unload closes the callbacks on the same script fiber, so there are no new
// metadata writes once a closed gate can forward to unwrapped stock clear.
static ACCESS: Mutex<()> = Mutex::new(());
pub struct Access { _guard: MutexGuard<'static, ()> }
pub fn try_access() -> Option<Access> {
    ACCESS.try_lock().ok().map(|guard| Access { _guard: guard })
}
impl Access {
    pub fn ready(&self, station: u64) -> bool {
        slot(station).is_some_and(|s| s.usable(station))
    }

    pub fn discard_before_construct(&mut self, station: u64) -> bool {
        let Some(old) = slot(station) else { return false; };
        if old.data == 0 { return true; }
        if !write(station + block::DECK + SLOT, Slot::default()) { return false; }
        // Old releases used a borrowed inline array. Never pass that to free.
        // Any other array here came from the stock setup or our game allocator.
        if old.data != station + block::TITLES {
            let release: Release = game(RELEASE);
            release(old.data);
        }
        true
    }

    pub fn install_game(&mut self, station: u64, id: u32) -> bool {
        let alloc: Allocate = game(ALLOC);
        let release: Release = game(RELEASE);
        install(station, id, |alignment, bytes| alloc(alignment, bytes), |p| release(p))
    }

    pub fn publish(&mut self, station: u64, id: u32) -> bool {
        let Some(current) = slot(station).filter(|s| s.usable(station)) else { return false; };
        write(current.data + ID, id) && write(station + block::TITLES + ID, id)
    }
}

pub(super) fn install(station: u64, id: u32, alloc: impl FnOnce(u32, u64)->u64, free: impl FnOnce(u64)) -> bool {
    let Some(old) = slot(station) else { return false; };
    let borrowed = old.data == station + block::TITLES;
    let reuse = old.data != 0 && !borrowed;
    if reuse && old.capacity == 0 { return false; } // do not overwrite a corrupt slot
    let data = if reuse { old.data } else { alloc(4, 8) };
    if data == 0 { return false; }
    let replacement = Slot { capacity: if reuse { old.capacity } else { 1 }, count: 1, data };
    // Finish the entry before publishing it. On failure release only an
    // unpublished new allocation, never one the game already owns.
    if write_all(data, &[0u32, id])
        && write(station + block::DECK + SLOT, replacement)
        && write(station + block::TITLES + ID, id)
    {
        return true;
    }
    if !reuse && slot(station).is_some_and(|s| s.data != data) {
        free(data);
    }
    false
}

pub fn clear_with(deck: u64, original: impl FnOnce(u64) -> i32) -> i32 {
    let _guard = ACCESS.lock().unwrap_or_else(|poisoned| poisoned.into_inner());
    // If upgrading a live old block, detach its borrowed pointer only. Normal
    // game-owned storage must reach stock clear unmodified, or it leaks.
    let station = deck - block::DECK;
    if slot(station).is_some_and(|s| s.data == station + block::TITLES) {
        write(deck + SLOT, Slot::default());
    }
    original(deck)
}
#[cfg(test)]
mod tests {
    use super::*;
    use super::super::{callback::Gate, memory::allocate};
    use std::{collections::BTreeSet, sync::Mutex};
    static HEAP: Mutex<BTreeSet<u64>> = Mutex::new(BTreeSet::new());
    fn alloc(alignment: u32, bytes: u64) -> u64 {
        assert_eq!((alignment, bytes), (4, 8), "match the game's title record allocator ABI");
        let p = Box::into_raw(Box::new([0u32; 2])) as u64;
        HEAP.lock().unwrap().insert(p);
        p
    }
    fn free(p: u64) {
        assert!(HEAP.lock().unwrap().remove(&p));
        unsafe { drop(Box::from_raw(p as *mut [u32; 2])); }
    }
    // Stand-in for the actual stock clear: it frees +0xc0 and clears its
    // count/capacity. A foreign pointer is a denied release, not a valid allocation.
    extern "system" fn stock_clear(deck: u64) -> i32 {
        let slot: Slot = read(deck + SLOT).unwrap();
        if slot.data != 0 {
            if !HEAP.lock().unwrap().contains(&slot.data) { return -1; }
            free(slot.data);
        }
        write(deck + SLOT, Slot::default());
        0
    }
    extern "system" fn active(deck: u64) -> i32 { clear_with(deck, |at| stock_clear(at)) }
    #[test]
    fn stock_clear_can_release_titles_after_gate_closes() {
        let station = allocate(0x2000).unwrap();
        let deck = station + block::DECK;
        assert!(install(station, 123, alloc, free));
        let slot: Slot = read(deck + SLOT).unwrap();
        let gate = Gate::new(stock_clear as *const () as u64, active as *const () as u64).unwrap();
        let cached: extern "system" fn(u64)->i32 = unsafe { std::mem::transmute(gate.entry()) };
        gate.close();
        assert_eq!(cached(deck), 0, "closed gate must forward a pointer owned by the game allocator");
        assert!(!HEAP.lock().unwrap().contains(&slot.data));
        assert_eq!(read::<Slot>(deck+SLOT).unwrap().data, 0);
    }
    #[test]
    fn restored_stock_method_can_clear_and_rebuild_the_same_station() {
        let station = allocate(0x2000).unwrap();
        let deck = station + block::DECK;
        for id in [42u32, 99] {
            assert!(install(station, id, alloc, free));
            let slot: Slot = read(deck + SLOT).unwrap();
            assert_eq!(read::<[u32; 2]>(slot.data), Some([0, id]));
            assert_eq!(stock_clear(deck), 0, "retained station is not stranded by direct stock clear");
            assert!(!HEAP.lock().unwrap().contains(&slot.data));
        }
    }

    #[test]
    fn active_clear_releases_owned_array_and_title_publish_retries_until_rebuild() {
        let station = allocate(0x2000).unwrap();
        let deck = station + block::DECK;
        {
            let mut access = Access { _guard: ACCESS.lock().unwrap() };
            assert!(install(station, 42, alloc, free));
            let current: Slot = read(deck+SLOT).unwrap();
            assert!(access.ready(station));
            assert!(access.publish(station, 123));
            assert_eq!(read::<[u32; 2]>(current.data), Some([0, 123]));
            assert_eq!(read::<u32>(station + block::TITLES + ID), Some(123));
        }
        let current: Slot = read(deck+SLOT).unwrap();
        let gate = Gate::new(stock_clear as *const () as u64, active as *const () as u64).unwrap();
        let call: extern "system" fn(u64)->i32 = unsafe { std::mem::transmute(gate.entry()) };
        assert_eq!(call(deck), 0);
        // Unconditionally zeroing +0xc0 in active clear loses the game allocation.
        assert!(!HEAP.lock().unwrap().contains(&current.data));
        let mut access = Access { _guard: ACCESS.lock().unwrap() };
        assert!(!access.publish(station, 456), "never write into cleared game memory");
        assert_eq!(read::<u32>(station + block::TITLES + ID), Some(123), "failed publish keeps current id");
        let retained = read::<u32>(station+block::TITLES+ID).unwrap();
        assert!(install(station, retained, alloc, free));
        assert!(access.publish(station, 456));
        let slot: Slot = read(deck+SLOT).unwrap();
        assert_eq!(read::<[u32; 2]>(slot.data), Some([0, 456]));
        drop(access);
        assert_eq!(stock_clear(deck), 0);
    }

    #[test]
    fn allocation_failure_does_not_publish_foreign_memory_and_stock_array_is_reused() {
        let station = allocate(0x2000).unwrap();
        let deck = station + block::DECK;
        assert!(!install(station, 7, |_, _| 0, |_| panic!("no allocation to free")));
        assert_eq!(read::<Slot>(deck+SLOT).unwrap().data, 0);
        let data = alloc(4, 8);
        write(deck+SLOT, Slot { capacity: 1, count: 1, data });
        assert!(install(station, 7, |_, _| panic!("reuse stock buffer"), free));
        assert_eq!(read::<Slot>(deck+SLOT).unwrap().data, data);
        assert_eq!(read::<[u32; 2]>(data), Some([0, 7]));
        assert_eq!(stock_clear(deck), 0);
    }

    #[test]
    fn clearing_and_late_publish_cannot_access_the_same_title() {
        let station = allocate(0x2000).unwrap();
        let deck = station + block::DECK;
        assert!(install(station, 1, alloc, free));
        let (entered_tx, entered_rx) = std::sync::mpsc::channel();
        let (finish_tx, finish_rx) = std::sync::mpsc::channel();
        let thread = std::thread::spawn(move || clear_with(deck, |at| {
            entered_tx.send(()).unwrap();
            finish_rx.recv().unwrap();
            stock_clear(at)
        }));
        entered_rx.recv_timeout(std::time::Duration::from_secs(2)).unwrap();
        assert!(try_access().is_none(), "script metadata must not wait or read while stock clear runs");
        finish_tx.send(()).unwrap();
        assert_eq!(thread.join().unwrap(), 0);
        let mut access = Access { _guard: ACCESS.lock().unwrap() };
        assert!(!access.publish(station, 2));
    }
}
