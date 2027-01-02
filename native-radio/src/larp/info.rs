use std::ffi::{CString, c_char};
use std::path::Path;

use super::memory::{allocate, game, image, matches, read, read_all, write, write_all};
use crate::{logo, vicehook};

type TextureFind = extern "system" fn(u64) -> u64;
type PoolLoad = extern "system" fn(*const c_char) -> u8;

const TABLE: u64 = 0x8;
const COUNT: u64 = 0x10;
const ENTRY_WORDS: usize = 6;

const TEXTURE_FIND: u64 = 0x04F6_6AC0;
const TEXTURE_FIND_PROLOGUE: [u8; 14] = [
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x80, 0x3d,
];
const POOL_LOAD: u64 = 0x03BD_D340;
const POOL_LOAD_PROLOGUE: [u8; 19] = [
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xec, 0x88, 0x02, 0x00, 0x00,
];
const POOL_DEVICE: u64 = 0x09C3_E068;
const POOL_COUNT: u64 = 0x0929_CF18;
const POOLS_MAX: u32 = 240;
const POOL_PATH_MAX: usize = 0xFB;

pub fn set(manager: u64, ours: &[u32], entries: &[(u32, u32, Option<u64>)]) -> bool {
    let Some((table, count)) = table(manager) else {
        return false;
    };
    let Some(known) = read_all::<[u32; ENTRY_WORDS]>(table, count) else {
        return false;
    };
    let mut all: Vec<[u32; ENTRY_WORDS]> = known
        .iter()
        .copied()
        .filter(|entry| !ours.contains(&entry[0]))
        .collect();
    all.extend(entries.iter().map(|(station, label, logo)| {
        // A map/track reset can make the lookup briefly miss even an already
        // loaded texture. Do not erase the same station's published key.
        let logo = logo.map(logo::texture).filter(|key| {
            is_loaded(*key) || known.iter().any(|entry| {
                entry[0] == *station && (u64::from(entry[2]) | (u64::from(entry[3]) << 32)) == *key
            })
        }).unwrap_or(0);
        [*station, *label, logo as u32, (logo >> 32) as u32, 0, 0]
    }));
    if all == known {
        return true;
    }
    // Real ViceHook and other plugins can keep their own overallocated wheel
    // table pointer. Replacing it when room already exists would leave their
    // icon/registration operations editing a stale table. Keep that pointer
    // and its capacity; publish only the changed suffix using the same
    // count-before-write protocol as the manager's station list.
    if let Some(cap) = read::<u16>(manager + COUNT + 2).map(usize::from) {
        if count <= cap && cap <= 1024 && all.len() <= cap {
            if self::table(manager) != Some((table, count)) || read::<u16>(manager + COUNT + 2) != Some(cap as u16) {
                return false;
            }
            let same = known.iter().zip(&all).take_while(|(a, b)| a == b).count();
            let tail = &all[same..];
            let offset = table + (same * size_of::<[u32; ENTRY_WORDS]>()) as u64;
            if write(manager + COUNT, same as u16)
                && (tail.is_empty() || write_all(offset, tail))
                && write(manager + COUNT, all.len() as u16) {
                return true;
            }
            // Restore the previously visible records if a bounded write fails.
            let original = &known[same..];
            if original.is_empty() || write_all(offset, original) {
                let _ = write(manager + COUNT, count as u16);
            }
            return false;
        }
    }
    let Some(ours) = allocate((all.len() + 1) * size_of::<[u32; ENTRY_WORDS]>()) else {
        return false;
    };
    let size = all.len() as u16;
    write_all(ours, &all) && write(manager + TABLE, ours) && write_all(manager + COUNT, &[size, size])
}

#[derive(Clone, Copy, PartialEq)]
pub enum LogoLoad {
    Loaded,
    NotReady,
    Failed,
}

pub fn compatible() -> bool {
    matches(image(TEXTURE_FIND), &TEXTURE_FIND_PROLOGUE) && matches(image(POOL_LOAD), &POOL_LOAD_PROLOGUE)
}
pub fn load_logo(key: u64, pool: &Path) -> LogoLoad {
    if !compatible() {
        return LogoLoad::Failed;
    }
    if is_loaded(logo::texture(key)) {
        return LogoLoad::Loaded;
    }
    let (Some(count), Some(1u64..)) = (read::<u32>(image(POOL_COUNT)), read(image(POOL_DEVICE))) else {
        return LogoLoad::NotReady;
    };
    if count >= POOLS_MAX {
        vicehook::log("the game holds no more logos: restart the game to see the new ones");
        return LogoLoad::Failed;
    }
    let Some(path) = pool
        .to_str()
        .filter(|path| path.len() < POOL_PATH_MAX && pool.is_file())
        .and_then(|path| CString::new(path).ok())
    else {
        return LogoLoad::Failed;
    };
    let load: PoolLoad = game(POOL_LOAD);
    if load(path.as_ptr()) != 0 && is_loaded(logo::texture(key)) {
        return LogoLoad::Loaded;
    }
    vicehook::log(&format!("the game did not take the logo {key:016x}"));
    LogoLoad::Failed
}

pub fn is_loaded(texture: u64) -> bool {
    if !matches(image(TEXTURE_FIND), &TEXTURE_FIND_PROLOGUE) {
        return false;
    }
    let find: TextureFind = game(TEXTURE_FIND);
    find(texture) != 0
}

// Only repair the existing info entry, never add or re-register a station.
// The caller has verified the texture is loaded. None means the listing or
// its table is not ready yet, so the ordinary settle pass can publish it.
pub fn repair_logo(manager: u64, station: u32, texture: u64) -> Option<bool> {
    let (table, count) = table(manager)?;
    let known = read_all::<[u32; ENTRY_WORDS]>(table, count)?;
    let index = known.iter().position(|entry| entry[0] == station)?;
    let entry = known[index];
    let old = u64::from(entry[2]) | (u64::from(entry[3]) << 32);
    if old == texture {
        return Some(false);
    }
    if self::table(manager) != Some((table, count)) { return None; }
    write_all(table + (index * size_of::<[u32; ENTRY_WORDS]>()) as u64 + 8,
              &[texture as u32, (texture >> 32) as u32]).then_some(true)
}

fn table(manager: u64) -> Option<(u64, usize)> {
    let table = read(manager + TABLE).filter(|table| *table != 0u64)?;
    Some((table, usize::from(read::<u16>(manager + COUNT)?)))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn shared_wheel_buffer_is_preserved_when_loader_reserved_capacity() {
        let mut rows = [[0u32; ENTRY_WORDS]; 5];
        rows[0] = [1, 2, 3, 4, 5, 6];
        rows[1] = [2, 3, 4, 5, 6, 7];
        let ptr = rows.as_mut_ptr() as u64;
        let mut manager = [0u64, ptr, u64::from(2u32 | (5u32 << 16))];
        let address = manager.as_mut_ptr() as u64;
        let hash = 0xBE6B6F99;
        assert!(set(address, &[hash], &[(hash, 99, None)]));
        assert_eq!(table(address), Some((ptr, 3)), "must keep the loader-owned buffer");
        assert_eq!(read::<u16>(address + COUNT + 2), Some(5));
        assert_eq!(rows[2][0], hash);
        assert!(set(address, &[hash], &[]));
        assert_eq!(table(address), Some((ptr, 2)));
        assert_eq!(rows[0], [1, 2, 3, 4, 5, 6]);
        assert_eq!(rows[1], [2, 3, 4, 5, 6, 7]);
    }

    #[test]
    fn temporary_texture_lookup_failure_does_not_clear_a_published_logo() {
        // Stand-in for the radio info table. There is deliberately no game
        // texture function in the test process, so is_loaded returns false.
        let key = logo::LOGO;
        let mut entries = [[0xBE6B6F99, 17, key as u32, (key >> 32) as u32, 0, 0]];
        let mut manager = [0u64, entries.as_mut_ptr() as u64, 1];
        let address = manager.as_mut_ptr() as u64;
        assert!(set(address, &[0xBE6B6F99], &[(0xBE6B6F99, 17, Some(key))]));
        let (table, count) = table(address).unwrap();
        let found = read_all::<[u32; ENTRY_WORDS]>(table, count).unwrap();
        assert_eq!(u64::from(found[0][2]) | (u64::from(found[0][3]) << 32), key,
                   "a transient lookup must not publish the blank tile");
    }

    #[test]
    fn a_blank_tile_is_repaired_without_replacing_the_table_or_neighbours() {
        let key = logo::LOGO;
        let mut entries = [[1u32, 2, 3, 4, 5, 6], [0xBE6B6F99, 17, 0, 0, 0, 0]];
        let mut manager = [0u64, entries.as_mut_ptr() as u64, 2];
        let address = manager.as_mut_ptr() as u64;
        assert_eq!(repair_logo(address, 0xBE6B6F99, key), Some(true));
        assert_eq!(repair_logo(address, 0xBE6B6F99, key), Some(false));
        assert_eq!(repair_logo(address, 9, key), None);
        assert_eq!(manager[1], entries.as_ptr() as u64);
        assert_eq!(entries[0], [1, 2, 3, 4, 5, 6]);
        assert_eq!(entries[1], [0xBE6B6F99, 17, key as u32, (key >> 32) as u32, 0, 0]);
        assert!(set(address, &[0xBE6B6F99], &[(0xBE6B6F99, 17, None)]));
        let (table, count) = table(address).unwrap();
        let records = read_all::<[u32; ENTRY_WORDS]>(table, count).unwrap();
        assert_eq!(&records[1][2..4], &[0, 0], "explicit removal still clears the icon");
    }
}
