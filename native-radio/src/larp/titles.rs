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
use std::sync::atomic::{AtomicU32, Ordering};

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

// The script fiber publishes a desired ID into permanent station storage.
// Only a game deck callback applies it to the owned array. The atomic word
// lives in the same permanent block: closed, cached clear thunks in a previous
// ASI generation use it too. Waiting is bounded by the short memory write,
// never by a game call or by another clear operation.
const WRITING: u32 = 0x8000_0000;
pub const CLEAR_OFFSET: i32 = block::TITLE_ACCESS as i32 - block::DECK as i32;

fn access(station: u64) -> &'static AtomicU32 {
    // All station blocks are VirtualAlloc'ed for process lifetime; this field
    // is naturally aligned and reserved exclusively for the atomic protocol.
    unsafe { &*((station + block::TITLE_ACCESS) as *const AtomicU32) }
}
struct WriteGuard(&'static AtomicU32);
impl Drop for WriteGuard {
    fn drop(&mut self) { self.0.store(0, Ordering::Release); }
}
fn try_write(station: u64) -> Option<WriteGuard> {
    let a = access(station);
    a.compare_exchange(0, WRITING, Ordering::Acquire, Ordering::Relaxed).ok().map(|_| WriteGuard(a))
}
pub fn idle(station: u64) -> bool {
    access(station).load(Ordering::Acquire) == 0
}

fn desired(station: u64) -> &'static AtomicU32 {
    unsafe { &*((station + block::TITLES + ID) as *const AtomicU32) }
}
pub fn queue(station: u64, id: u32) -> bool {
    // Only the script fiber writes this cache; its aligned 32-bit ID is
    // independent of the game's allocation and survives a deck clear.
    desired(station).store(id, Ordering::Release);
    true
}
fn applied(station: u64) -> &'static AtomicU32 {
    unsafe { &*((station + block::TITLE_APPLIED) as *const AtomicU32) }
}
// Do not read the game's title pointer from the script. Snapshot the two
// permanent words only when no apply is in flight. Once released, the only
// ID a callback can apply before the next script queue is this same desired
// ID. Old-generation blocks with no acknowledgement wait for their first
// apply; never guess which title the game still shows.
pub fn protected_ids(station: u64) -> Option<[u32;2]> {
    let _guard = try_write(station)?;
    let shown = applied(station).load(Ordering::Acquire);
    (shown != 0).then(|| [desired(station).load(Ordering::Acquire), shown])
}
pub fn apply(deck: u64) -> bool {
    let station = deck - block::DECK;
    let Some(_guard) = try_write(station) else { return false; };
    let Some(current) = slot(station).filter(|s| s.usable(station)) else { return false; };
    let id = desired(station).load(Ordering::Acquire);
    let ok = read::<u32>(current.data + ID) == Some(id) || write(current.data + ID, id);
    if ok { applied(station).store(id, Ordering::Release); }
    ok
}

// A short embedded-deck write shares the existing clear guard. No game
// calls, lock waits or reads through the game-owned title pointer.
pub(super) fn with_live_deck(station: u64, write_field: impl FnOnce(u64) -> bool) -> bool {
    let Some(_guard) = try_write(station) else { return false; };
    if !slot(station).is_some_and(|s| s.usable(station)) { return false; }
    write_field(station + block::DECK)
}
// Only reconstruct an unlisted/fully removed deck; by then the game's clear
// has freed its array. Do not proactively free a still-live game's title.
pub fn empty(station: u64) -> bool {
    idle(station) && slot(station).is_some_and(|s| s.data == 0)
}
pub fn install_game(station: u64, id: u32) -> bool {
    let alloc: Allocate = game(ALLOC);
    let release: Release = game(RELEASE);
    install(station, id, |alignment, bytes| alloc(alignment, bytes), |p| release(p))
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
        && queue(station, id)
    {
        applied(station).store(id, Ordering::Release);
        return true;
    }
    if !reuse && slot(station).is_some_and(|s| s.data != data) {
        free(data);
    }
    false
}

#[cfg(test)]
mod tests {
    use super::*;
    use super::super::{callback::{Gate, guarded_clear}, memory::{allocate, function}};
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
    // Stand-in for actual stock clear: it frees +0xc0 and clears its
    // count/capacity. A foreign pointer is a denied release.
    extern "system" fn stock_clear(deck: u64) -> i32 {
        let slot: Slot = read(deck + SLOT).unwrap();
        if slot.data != 0 {
            if !HEAP.lock().unwrap().contains(&slot.data) { return -1; }
            free(slot.data);
        }
        write(deck + SLOT, Slot::default());
        0
    }
    fn clear_wrapper() -> u64 {
        guarded_clear(stock_clear as *const () as u64, CLEAR_OFFSET).unwrap()
    }
    #[test]
    fn stock_clear_can_release_titles_after_gate_closes() {
        let station = allocate(0x2000).unwrap();
        let deck = station + block::DECK;
        assert!(install(station, 123, alloc, free));
        let current: Slot = read(deck + SLOT).unwrap();
        let wrapper = clear_wrapper();
        let gate = Gate::new(wrapper, wrapper).unwrap();
        let cached: extern "system" fn(u64)->i32 = function(gate.entry());
        gate.close();
        assert_eq!(cached(deck), 0);
        assert!(idle(station));
        assert!(!HEAP.lock().unwrap().contains(&current.data));
        assert_eq!(read::<Slot>(deck+SLOT).unwrap().data, 0);
    }
    #[test]
    fn even_direct_stock_clear_can_release_and_rebuild_the_same_station() {
        let station = allocate(0x2000).unwrap();
        let deck = station + block::DECK;
        for id in [42u32, 99] {
            assert!(install(station, id, alloc, free));
            let current: Slot = read(deck + SLOT).unwrap();
            assert_eq!(read::<[u32; 2]>(current.data), Some([0, id]));
            assert_eq!(stock_clear(deck), 0);
            assert!(!HEAP.lock().unwrap().contains(&current.data));
            assert!(empty(station));
        }
    }
    #[test]
    fn queue_is_independent_of_game_array_and_game_callback_applies_latest_id() {
        let station = allocate(0x2000).unwrap();
        let deck = station + block::DECK;
        assert!(install(station, 42, alloc, free));
        let current: Slot = read(deck+SLOT).unwrap();
        assert!(queue(station, 123));
        assert!(queue(station, 456));
        assert_eq!(read::<[u32; 2]>(current.data), Some([0, 42]), "script must never dereference the game-owned array");
        assert!(apply(deck));
        assert_eq!(read::<[u32; 2]>(current.data), Some([0, 456]));
        let wrapper = clear_wrapper();
        let gate = Gate::new(wrapper, wrapper).unwrap();
        let call: extern "system" fn(u64)->i32 = function(gate.entry());
        assert_eq!(call(deck), 0);
        assert!(!HEAP.lock().unwrap().contains(&current.data));
        assert!(queue(station, 789));
        assert!(!apply(deck), "never write into cleared game memory");
        let retained = read::<u32>(station+block::TITLES+ID).unwrap();
        assert_eq!(retained, 789);
        assert!(install(station, retained, alloc, free));
        let current: Slot = read(deck+SLOT).unwrap();
        assert_eq!(read::<[u32; 2]>(current.data), Some([0, 789]));
        assert_eq!(stock_clear(deck), 0);
    }
    #[test]
    fn mixer_gain_updates_only_live_uncontended_deck() {
        let station=allocate(0x2000).unwrap();
        let deck=station+block::DECK;
        let gain=deck+0x210;
        write(gain, -17.0f32);
        super::super::sound::set_volume(station, 3.0);
        assert_eq!(read::<f32>(gain), Some(-17.0), "no write to uninitialised deck");
        assert!(install(station,42,alloc,free));
        super::super::sound::set_volume(station, 6.0206);
        assert_eq!(read::<f32>(gain), Some(6.0206-10.0));
        let guard=try_write(station).unwrap();
        super::super::sound::set_volume(station,0.0);
        assert_eq!(read::<f32>(gain), Some(6.0206-10.0), "busy clear or title update must defer gain");
        drop(guard);
        super::super::sound::set_volume(station,0.0);
        assert_eq!(read::<f32>(gain), Some(-10.0));
        assert_eq!(stock_clear(deck),0);
        super::super::sound::set_volume(station,6.0206);
        assert_eq!(read::<f32>(gain),Some(-10.0),"cleared deck must not be changed");
        assert!(install(station,42,alloc,free));
        super::super::sound::set_volume(station,6.0206);
        assert_eq!(read::<f32>(gain),Some(6.0206-10.0));
        assert_eq!(stock_clear(deck),0);
    }
    #[test]
    fn protected_ids_include_game_applied_title_until_callback_advances() {
        let station=allocate(0x2000).unwrap();
        let deck=station+block::DECK;
        assert!(queue(station,17));
        assert_eq!(protected_ids(station),None,"old generation without acknowledgement waits");
        assert!(install(station,42,alloc,free));
        assert!(queue(station,123));
        assert_eq!(protected_ids(station),Some([123,42]));
        assert!(queue(station,456));
        assert_eq!(protected_ids(station),Some([456,42]));
        assert!(apply(deck));
        assert_eq!(protected_ids(station),Some([456,456]));
        let guard=try_write(station).unwrap();
        assert_eq!(protected_ids(station),None,"busy callback must not wait");
        drop(guard);
        assert_eq!(stock_clear(deck),0);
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
    // Use per-station test words in its otherwise unused tail; the wrapper
    // doesn't reference a global in either the old or the new module.
    const ENTERED: u64 = 0x7e0;
    const FINISH: u64 = 0x7e4;
    fn flag(station: u64, offset: u64) -> &'static AtomicU32 {
        unsafe { &*((station + offset) as *const AtomicU32) }
    }
    extern "system" fn blocking_clear(deck: u64) -> i32 {
        let station = deck-block::DECK;
        flag(station, ENTERED).store(1, Ordering::Release);
        while flag(station, FINISH).load(Ordering::Acquire) == 0 { std::thread::yield_now(); }
        stock_clear(deck)
    }
    #[test]
    fn stale_clear_waits_only_for_the_short_title_write() {
        let station = allocate(0x2000).unwrap();
        let deck = station + block::DECK;
        assert!(install(station, 1, alloc, free));
        let guard = try_write(station).unwrap();
        let (attempt, started) = std::sync::mpsc::channel();
        let wrapper = guarded_clear(blocking_clear as *const () as u64, CLEAR_OFFSET).unwrap();
        let gate = Gate::new(wrapper, wrapper).unwrap();
        gate.close();
        let cached: extern "system" fn(u64)->i32 = function(gate.entry());
        let thread = std::thread::spawn(move || {
            attempt.send(()).unwrap();
            cached(deck)
        });
        started.recv_timeout(std::time::Duration::from_secs(2)).unwrap();
        std::thread::sleep(std::time::Duration::from_millis(10));
        let remained_outside = flag(station, ENTERED).load(Ordering::Acquire) == 0;
        drop(guard);
        let deadline = std::time::Instant::now() + std::time::Duration::from_secs(2);
        while flag(station, ENTERED).load(Ordering::Acquire)==0 && std::time::Instant::now()<deadline {
            std::thread::yield_now();
        }
        let entered = flag(station, ENTERED).load(Ordering::Acquire) != 0;
        flag(station, FINISH).store(1, Ordering::Release);
        assert_eq!(thread.join().unwrap(), 0);
        assert!(remained_outside && entered && empty(station));
    }

    #[test]
    fn previous_generations_closed_gate_blocks_new_writer_without_blocking_script() {
        let station = allocate(0x2000).unwrap();
        let deck = station + block::DECK;
        assert!(install(station, 1, alloc, free));
        let wrapper = guarded_clear(blocking_clear as *const () as u64, CLEAR_OFFSET).unwrap();
        let old_gate = Gate::new(wrapper, wrapper).unwrap();
        old_gate.close();
        let cached: extern "system" fn(u64)->i32 = function(old_gate.entry());
        let thread = std::thread::spawn(move || cached(deck));
        let deadline = std::time::Instant::now() + std::time::Duration::from_secs(2);
        while flag(station, ENTERED).load(Ordering::Acquire) == 0 && std::time::Instant::now()<deadline {
            std::thread::yield_now();
        }
        let entered = flag(station, ENTERED).load(Ordering::Acquire) != 0;
        let busy = !idle(station);
        let queued = queue(station, 2);
        let applied = apply(deck);
        flag(station, FINISH).store(1, Ordering::Release);
        assert_eq!(thread.join().unwrap(), 0);
        assert!(entered && busy && queued && !applied, "closed gate must use the process-owned access word");
        assert!(idle(station) && empty(station));
        assert!(!apply(deck));
    }
}
