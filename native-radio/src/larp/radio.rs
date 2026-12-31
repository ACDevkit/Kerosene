use std::path::Path;
use std::time::{Duration, Instant};

use super::memory::{game, image, read, read_all, write, write_all};
use super::{Signature, block, info, sound, text, titles};
use crate::{logo, vicehook};

#[derive(Debug, Clone, PartialEq)]
pub struct Listing {
    pub hash: u32,
    pub name: String,
    pub logo: Option<u64>,
}

#[derive(Default)]
pub struct Radio {
    listings: Vec<Listing>,
    volume: f32,
    gain_pending: bool,
    settled: bool,
    logos: Vec<LogoWatch>,
    names: NamePublication,
    songs: text::SongIds,
}

// UI publication may become available after station registration has settled.
#[derive(Default)]
struct NamePublication {
    pending: Vec<(u32, String)>,
    next: Option<Instant>,
}
impl NamePublication {
    fn replace(&mut self, pending: Vec<(u32, String)>) {
        self.pending = pending;
        self.next = None;
    }
    fn poll(&mut self, now: Instant, mut publish: impl FnMut(u32, &str) -> bool) {
        if self.pending.is_empty() || self.next.is_some_and(|next| now < next) { return; }
        self.next = Some(now + Duration::from_secs(1));
        self.pending.retain(|(number, name)| !publish(*number, name));
    }
}

// Checking a loaded key is cheap; loading a pool is not and permanently uses
// one of the game's limited pool slots. Retry after a reset, but bound loads.
struct LogoWatch {
    key: u64,
    next: Option<Instant>,
    loads: u8,
}
impl LogoWatch {
    fn new(key: u64) -> Self { Self { key, next: None, loads: 0 } }
    fn due(&mut self, now: Instant) -> bool {
        if self.next.is_some_and(|next| now < next) { return false; }
        self.next = Some(now + Duration::from_secs(2));
        true
    }
    fn may_load(&self) -> bool { self.loads < 3 }
    fn note_load(&mut self, result: info::LogoLoad) {
        if result != info::LogoLoad::NotReady { self.loads += 1; }
    }
}

type Settings = [u32; 16];
type Construct = extern "system" fn(u64, u64) -> u64;
type Single = extern "system" fn(u64);
type RequestInit = extern "system" fn(*mut DeckRequest) -> u64;
type DeckSetup = extern "system" fn(u64, u64, *mut DeckRequest) -> u8;
type Records = extern "system" fn(u32) -> u64;
type RecordFind = extern "system" fn(u64, u32, u32) -> u64;
type RecordHash = extern "system" fn(u32) -> u32;
type DeckStart = extern "system" fn(u64, f64);

#[repr(C, align(16))]
struct DeckRequest([u64; 40]);

pub const CHANGED: u64 = 0x978;

const MANAGER: u64 = 0x0AB5_CDF8;
const LIST: u64 = 0x40;
const COUNT: u64 = 0x840;
const WHEEL: u64 = 0x964;
const CURRENT: u64 = 0xF60;
const STATIONS_MAX: usize = 255;

const STATION_CONSTRUCT: u64 = 0x0198_4410;
const STATION_INIT: u64 = 0x0242_ECB0;
const STATION_TIMER: u64 = 0x8;
const STATION_DECK_COUNT: u64 = 0x14;
const STATION_DECKS: u64 = 0x20;
const STATION_SETTINGS: u64 = 0x360;
const STATION_HAS_NO_MUSIC: u64 = 0x651;
const NO_TIMER: u16 = u16::MAX;

const SETTINGS_NAME: usize = 2;
const SETTINGS_ORDER: usize = 3;
const SETTINGS_SPEECH: usize = 14;
const SETTINGS_TRACKS: usize = 15;
const NOT_LISTED: u32 = 0xc00;
const OFF_WHEEL: u32 = 0x400;
const NOT_FOUND: u32 = 0x3000;
const HIDDEN: u32 = 0x1000;
const ORDER_STEP: u32 = 1000;

const DECK_CONSTRUCT: u64 = 0x0117_43C0;
const DECK_SETUP: u64 = 0x011B_0A90;
const DECK_START_AT: u64 = 0x011B_0AE0;
const DECK_REQUEST_INIT: u64 = 0x009B_2EC0;
const DECK_START: u64 = 0x80;
const DECK_LENGTH: u64 = 0x350;
const ENDLESS: f64 = 1_000_000.0;
const REQUEST_CATEGORY: usize = 2;
const REQUEST_TRACK: usize = 3;

const RECORDS: u64 = 0x04DD_B100;
const RECORD_FIND: u64 = 0x04E7_E0F0;
const RECORD_HASH: u64 = 0x04E6_6270;
const SOUND_RECORDS: u32 = 1;
const RADIO_RECORDS: u32 = 2;
const CATEGORY_RECORD: u32 = 0x1c;
const SONG_CATEGORY: u32 = 0x2BE4_2A81;
const CHUNKS: u64 = 0x58;
const CHUNK_COUNT: u64 = 0x1c;
const CHUNK_NAMES: u64 = 0x28;
const CHUNK_NAMES_MAX: usize = 0x8_0000;
const SOUND_REFERENCE: u32 = 0x0018_0000;
const TRACK_HEADER: [u8; 8] = [0x0f, 0xaa, 0xaa, 0xaa, 0xaa, 0, 0, 0];

pub const KNOWN: [Signature; 9] = [
    (STATION_CONSTRUCT, [0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xec]),
    (STATION_INIT, [0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57]),
    (DECK_CONSTRUCT, [0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x48, 0x89]),
    (DECK_SETUP, [0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48]),
    (DECK_START_AT, [0x56, 0x48, 0x83, 0xec, 0x30, 0xc5, 0xf9, 0x29]),
    (DECK_REQUEST_INIT, [0x56, 0x48, 0x83, 0xec, 0x20, 0x48, 0x89, 0xce]),
    (RECORDS, [0x48, 0x63, 0xc1, 0x48, 0x8d, 0x15, 0x96, 0x32]),
    (RECORD_FIND, [0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x20, 0x45]),
    (RECORD_HASH, [0x48, 0x83, 0xec, 0x38, 0x48, 0x8d, 0x54, 0x24]),
];

impl Radio {
    pub fn set_gain(&mut self, db: f32) -> bool {
        if !db.is_finite() { return false; }
        let db = db.clamp(0.0, 6.0206);
        if self.volume != db {
            self.volume = db;
            self.gain_pending = true;
        }
        true
    }

    // Retry a short game field write without invalidating the wheel or
    // re-registering a station. Only our listed KERO hash is eligible.
    fn apply_gain_with(&mut self, hash: u32, apply: impl FnOnce(u32, f32) -> bool) -> bool {
        if !self.listings.iter().any(|entry| entry.hash == hash) { return false; }
        if !self.gain_pending { return true; }
        if !apply(hash, self.volume) { return false; }
        self.gain_pending = false;
        true
    }

    pub fn apply_gain(&mut self, hash: u32) -> bool {
        self.apply_gain_with(hash, |h, db| registered_station(h).is_some_and(|station| sound::set_volume(station, db)))
    }

    pub fn show(&mut self, listings: Vec<Listing>) {
        if self.listings == listings { return; }
        self.listings = listings;
        self.settled = false;
        self.gain_pending = true;
        self.names.replace(Vec::new());
    }

    pub fn settled(&mut self) -> bool {
        self.settled &= !sound::take_dropped() &&
            self.listings.iter().all(|l| station_of(l.hash)
                .is_some_and(|station| read::<u32>(station + STATION_DECK_COUNT) == Some(1)));
        self.settled
    }

    pub fn settle(&mut self) {
        // A newly rebuilt deck needs our desired gain even when the slider
        // itself did not change. Retry if the short write is busy.
        self.gain_pending = true;
        let Some((manager, list)) = manager().and_then(|manager| Some((manager, stations(manager)?))) else {
            return;
        };
        let (ours, games): (Vec<u64>, Vec<u64>) = list
            .iter()
            .copied()
            .partition(|station| block::number(*station).is_some());
        let timer = block::all().into_iter().find_map(timer_of);
        let shown = |station: &u64| {
            block::hash_of(*station).is_some_and(|hash| self.listings.iter().any(|listing| listing.hash == hash))
        };
        let heard: Vec<u64> = ours
            .into_iter()
            .filter(|station| !shown(station) && in_use(manager, *station))
            .collect();
        let room = STATIONS_MAX
            .saturating_sub(games.len() + heard.len())
            .min(if timer.is_some() { STATIONS_MAX } else { 1 });
        let last = games
            .iter()
            .filter_map(|station| settings_of(*station))
            .map(|settings| settings[SETTINGS_ORDER])
            .max()
            .unwrap_or(0);
        // A stock clear may still be unwinding its old deck. Keep the wheel
        // list intact until setup can safely publish the requested stations.
        let Some(stations): Option<Vec<u64>> = self
            .listings
            .iter()
            .take(room)
            .enumerate()
            .map(|(at, listing)| self.station(listing, &games, timer, last + (at as u32 + 1) * ORDER_STEP))
            .collect() else { return; };
        let stays = |station: &u64| games.contains(station) || heard.contains(station) || stations.contains(station);
        let mut kept: Vec<u64> = list.iter().copied().filter(stays).collect();
        kept.extend(stations.iter().filter(|station| !list.contains(station)));
        let entries: Vec<_> = self
            .listings
            .iter()
            .zip(&stations)
            .filter_map(|(listing, station)| {
                Some((listing.hash, text::name_label(block::number(*station)?), listing.logo))
            })
            .collect();
        let known: Vec<u32> = block::all()
            .iter()
            .filter(|block| !heard.contains(block))
            .filter_map(|block| block::hash_of(*block))
            .collect();
        let listed = info::set(manager, &known, &entries);
        if kept != list && !replace(manager, &list, &kept) {
            return;
        }
        self.names.replace(self.listings.iter().zip(&stations).filter_map(|(listing, station)| {
            Some((block::number(*station)?, listing.name.clone()))
        }).collect());
        self.publish_names();
        write(manager + CHANGED, 1u8);
        let waiting = stations.iter().filter(|station| !started(**station)).count();
        self.settled = heard.is_empty()
            && waiting == 0
            && stations.len() == self.listings.len().min(STATIONS_MAX.saturating_sub(games.len()));
        if self.settled {
            vicehook::log(&format!(
                "{} stations on the radio beside the game's {}, listed {listed}",
                stations.len(),
                games.len()
            ));
        }
    }

    pub fn publish_names(&mut self) {
        self.names.poll(Instant::now(), text::show_name);
    }

    pub fn tuned(&self) -> Option<u32> {
        let current = read::<u64>(manager()? + CURRENT).filter(|station| *station != 0)?;
        Self::hash_at(current)
    }

    pub fn hash_at(station: u64) -> Option<u32> {
        block::number(station)?;
        block::hash_of(station)
    }

    #[cfg(not(test))]
    pub fn tune_station(&self, hash: u32) -> Option<u64> {
        self.listings.iter().find(|listing| listing.hash == hash)?;
        registered_station(hash)
    }

    pub fn show_song(&mut self, hash: u32, title: &str, artist: &str) -> bool {
        let Some(station) = station_of(hash) else {
            return false;
        };
        let (Some(number), Some(protected)) = (block::number(station), titles::protected_ids(station)) else {
            return false;
        };
        let id = self.songs.id_protected(number, protected, title, artist);
        text::show_song(id, title, artist, protected) && titles::queue(station, id)
    }

    pub fn show_next_logo(&mut self, folder: &Path) -> bool {
        let now = Instant::now();
        for listing in &self.listings {
            let Some(key) = listing.logo else { continue; };
            let index = self.logos.iter().position(|w| w.key == key).unwrap_or_else(|| {
                self.logos.push(LogoWatch::new(key)); self.logos.len() - 1
            });
            let watch = &mut self.logos[index];
            if !watch.due(now) { continue; }
            let texture = logo::texture(key);
            if !info::is_loaded(texture) {
                if !watch.may_load() || !logo::has_pool(folder, key) { continue; }
                let result = info::load_logo(key, &logo::pool_name(folder, key));
                watch.note_load(result);
                match result {
                    info::LogoLoad::NotReady => continue,
                    info::LogoLoad::Failed => { vicehook::log("native station logo unavailable"); continue; }
                    info::LogoLoad::Loaded => vicehook::log("native station logo loaded"),
                }
            }
            if let Some(manager) = manager() {
                match info::repair_logo(manager, listing.hash, texture) {
                    Some(false) => continue,
                    Some(true) => {
                        if write(manager + CHANGED, 1u8) {
                            vicehook::log("native station logo restored in existing listing");
                            continue;
                        }
                    }
                    None => {}
                }
            }
            // First registration or a rebuilt game table: let settle create it.
            self.settled = false;
            return true;
        }
        false
    }

    pub fn leave(&self) {
        for station in block::all() {
            sound::give_back(station);
        }
        let Some((manager, list)) = manager().and_then(|manager| Some((manager, stations(manager)?))) else {
            return;
        };
        let stays = |station: &u64| block::number(*station).is_none() || in_use(manager, *station);
        let kept: Vec<u64> = list.iter().copied().filter(stays).collect();
        let gone: Vec<u32> = list
            .iter()
            .filter(|station| !stays(station))
            .filter_map(|station| block::hash_of(*station))
            .collect();
        info::set(manager, &gone, &[]);
        let left = replace(manager, &list, &kept) && write(manager + CHANGED, 1u8);
        vicehook::log(&format!("{} stations taken off the radio {left}", gone.len()));
    }

    fn station(&self, listing: &Listing, games: &[u64], timer: Option<u16>, order: u32) -> Option<u64> {
        let station = match station_of(listing.hash) {
            Some(station) => refresh(station, listing.hash)?,
            None => build(games, listing.hash, timer)?,
        };
        let placed = write(station + block::SETTINGS + SETTINGS_ORDER as u64 * 4, order);
        sound::set_volume(station, self.volume);

        placed.then_some(station)
    }
}

fn registered_station(hash: u32) -> Option<u64> {
    let station = station_of(hash)?;
    (stations(manager()?)?.contains(&station) && read::<u32>(station + STATION_DECK_COUNT) == Some(1)).then_some(station)
}

pub fn station_of(hash: u32) -> Option<u64> {
    block::all()
        .into_iter()
        .find(|block| block::hash_of(*block) == Some(hash))
}

fn refresh(station: u64, hash: u32) -> Option<u64> {
    let track = track_record(hash)?;
    // The game removes the deck only after clear and destructor have both
    // returned (0x1479520). Never re-construct a deck still on its list.
    let kept = read::<u32>(station + STATION_DECK_COUNT)? > 0;
    if !titles::idle(station) { return None; }
    let has_deck = write_all(station + block::TRACK, &track) && (kept || add_deck(station));
    (has_deck && sound::take_over(station)).then_some(station)
}

fn build(games: &[u64], hash: u32, timer: Option<u16>) -> Option<u64> {
    let Some(mut settings) = plain_settings(games) else {
        vicehook::log("no plain wheel station to take the settings layout from: no station added");
        return None;
    };
    let Some(track) = track_record(hash) else {
        vicehook::log("the game has no sound for outside audio: no station added");
        return None;
    };
    settings[SETTINGS_NAME] = hash;
    settings[SETTINGS_TRACKS] = 0;
    let station = block::create(sound::BLOCK)?;
    if !write(station + block::SETTINGS, settings) || !write_all(station + block::TRACK, &track) {
        return None;
    }
    let construct: Construct = game(STATION_CONSTRUCT);
    let init: Single = game(STATION_INIT);
    construct(station, station + block::SETTINGS);
    init(station);
    write(station + STATION_HAS_NO_MUSIC, 0u8);
    if let Some(timer) = timer {
        write(station + STATION_TIMER, timer);
    }
    sound::build_ring(station);
    let first_song = text::empty_id(block::number(station)?);
    if !write_all(station + block::TITLES, &[0, first_song]) || !add_deck(station) || !sound::take_over(station) {
        vicehook::log("the game refused the endless track: no station added");
        return None;
    }
    Some(station)
}

fn add_deck(station: u64) -> bool {
    let records: Records = game(RECORDS);
    let find: RecordFind = game(RECORD_FIND);
    let init: RequestInit = game(DECK_REQUEST_INIT);
    let construct: Single = game(DECK_CONSTRUCT);
    let setup: DeckSetup = game(DECK_SETUP);
    let deck = station + block::DECK;
    let mut request = DeckRequest([0; 40]);
    init(&mut request);
    request.0[REQUEST_CATEGORY] = find(records(RADIO_RECORDS), SONG_CATEGORY, CATEGORY_RECORD);
    request.0[REQUEST_TRACK] = station + block::TRACK;
    if read::<u32>(station + STATION_DECK_COUNT) != Some(0) || !titles::empty(station) { return false; }
    construct(deck);
    let ready = setup(deck, station, &mut request) != 0
        && read(station + block::TITLES + titles::ID).is_some_and(|id|
            write(deck + DECK_LENGTH, ENDLESS)
                && titles::install_game(station, id)
                && write(station + STATION_DECKS, deck)
                && write(station + STATION_DECK_COUNT, 1u32));
    if !ready && read::<u32>(station + STATION_DECK_COUNT) == Some(0) {
        sound::discard_unlisted(deck);
    }
    ready
}

fn started(station: u64) -> bool {
    let deck = station + block::DECK;
    let is_set = || read::<f64>(deck + DECK_START).is_some_and(|at| at >= 0.0);
    if is_set() || timer_of(station).is_none() {
        return is_set();
    }
    let start: DeckStart = game(DECK_START_AT);
    start(deck, 0.0);
    is_set()
}

fn track_record(hash: u32) -> Option<Vec<u8>> {
    let records: Records = game(RECORDS);
    let hash_of: RecordHash = game(RECORD_HASH);
    let chunk: u64 = read(records(SOUND_RECORDS) + CHUNKS)?;
    let names = read(chunk + CHUNK_NAMES)?;
    let sound =
        SOUND_REFERENCE | sound_index(names, (read::<u32>(chunk + CHUNK_COUNT)? as usize).min(CHUNK_NAMES_MAX))?;
    if hash_of(sound) != sound::OUTSIDE_AUDIO {
        return None;
    }
    let fields = [hash, sound, u32::MAX];
    Some(
        TRACK_HEADER
            .into_iter()
            .chain(fields.into_iter().flat_map(u32::to_le_bytes))
            .collect(),
    )
}

fn sound_index(names: u64, count: usize) -> Option<u32> {
    static FOUND: std::sync::Mutex<Option<(u64, u32)>> = std::sync::Mutex::new(None);
    let mut found = FOUND.lock().ok()?;
    let known = found.filter(|(table, at)| {
        *table == names && read::<u64>(names + u64::from(*at) * 8).map(|name| name as u32) == Some(sound::OUTSIDE_AUDIO)
    });
    if known.is_none() {
        let at = read_all::<u64>(names, count)?
            .iter()
            .position(|name| *name as u32 == sound::OUTSIDE_AUDIO)?;
        *found = Some((names, at as u32));
    }
    found.map(|(_, at)| at)
}

fn plain_settings(stations: &[u64]) -> Option<Settings> {
    let current = read::<u64>(manager()? + CURRENT);
    stations
        .iter()
        .skip(1)
        .filter(|station| Some(**station) != current)
        .filter_map(|station| settings_of(*station))
        .filter(|settings| {
            settings[0] & NOT_LISTED != OFF_WHEEL && settings[0] & NOT_FOUND != HIDDEN && settings[SETTINGS_SPEECH] == 0
        })
        .min_by_key(|settings| settings[SETTINGS_TRACKS])
}

fn replace(manager: u64, old: &[u64], new: &[u64]) -> bool {
    let same = old.iter().zip(new).take_while(|(old, new)| old == new).count();
    let shorter = same.min(new.len()) as u32;
    let wheel = read::<u32>(manager + WHEEL).unwrap_or(0);
    let mut tail = new[same..].to_vec();
    tail.resize(tail.len().max(old.len() - same), 0);
    write(manager + WHEEL, wheel.min(shorter))
        && write(manager + COUNT, shorter)
        && write_all(manager + LIST + same as u64 * 8, &tail)
        && write(manager + COUNT, new.len() as u32)
}

fn stations(manager: u64) -> Option<Vec<u64>> {
    let count = read::<u32>(manager + COUNT)? as usize;
    let wheel = read::<u32>(manager + WHEEL)? as usize;
    if !(2..=STATIONS_MAX + 1).contains(&count) || wheel < 2 || wheel > count {
        vicehook::log(&format!(
            "unexpected radio list: {count} stations, {wheel} on the wheel"
        ));
        return None;
    }
    read_all(manager + LIST, count)
}

fn in_use(manager: u64, station: u64) -> bool {
    read(manager + CURRENT) == Some(station) || sound::is_heard(station)
}

fn timer_of(station: u64) -> Option<u16> {
    read(station + STATION_TIMER).filter(|timer| *timer != NO_TIMER)
}

fn settings_of(station: u64) -> Option<Settings> {
    read(read::<u64>(station + STATION_SETTINGS)?)
}

fn manager() -> Option<u64> {
    read(image(MANAGER)).filter(|manager| *manager != 0)
}

#[cfg(test)]
mod selection_tests {
    use super::*;

    #[test]
    fn player_selection_accepts_only_owned_native_blocks() {
        let hash = 0xBE6B_6F99u32;
        let station = block::create(0x1000).expect("native station block");
        assert!(write(station + block::SETTINGS + block::SETTINGS_NAME, hash));
        let foreign = super::super::memory::allocate(0x1000).expect("foreign station block");
        assert!(write(foreign + block::SETTINGS + block::SETTINGS_NAME, hash));
        assert_eq!(Radio::hash_at(station), Some(hash));
        assert_eq!(Radio::hash_at(foreign), None, "same hash alone cannot establish ownership");
        assert_eq!(Radio::hash_at(0), None);
    }
}

#[cfg(test)]
mod logo_tests {
    use super::*;

    #[test]
    fn station_name_retries_without_reregistering() {
        let t = Instant::now();
        let mut names = NamePublication::default();
        names.replace(vec![(7, "KERO Radio".to_owned())]);
        let mut attempts = 0;
        names.poll(t, |number, name| {
            attempts += 1;
            assert_eq!((number, name), (7, "KERO Radio"));
            false
        });
        names.poll(t + Duration::from_millis(250), |_, _| { attempts += 1; true });
        assert_eq!(attempts, 1, "must rate-limit a rejected publication");
        names.poll(t + Duration::from_secs(1), |number, name| {
            attempts += 1;
            assert_eq!((number, name), (7, "KERO Radio"));
            true
        });
        names.poll(t + Duration::from_secs(2), |_, _| { attempts += 1; true });
        assert_eq!(attempts, 2, "retry once and stop after success");
        names.replace(vec![(7, "New name".to_owned())]);
        names.replace(Vec::new());
        names.poll(t + Duration::from_secs(3), |_, _| { attempts += 1; true });
        assert_eq!(attempts, 2, "never retry a removed listing");
    }

    #[test]
    fn logo_recovery_is_periodic_and_bounds_pool_allocations() {
        let t = Instant::now();
        let mut watch = LogoWatch::new(logo::LOGO);
        assert!(watch.due(t));
        assert!(!watch.due(t + Duration::from_secs(1)));
        assert!(watch.due(t + Duration::from_secs(2)));
        for _ in 0..10 { watch.note_load(info::LogoLoad::NotReady); }
        assert!(watch.may_load());
        watch.note_load(info::LogoLoad::Loaded);
        assert!(watch.may_load(), "a logo lost after first load can retry");
        watch.note_load(info::LogoLoad::Failed);
        assert!(watch.may_load());
        watch.note_load(info::LogoLoad::Loaded);
        assert!(!watch.may_load(), "pool loads must be bounded");
        assert!(watch.due(t + Duration::from_secs(4)), "still repair a loaded key after exhausting load attempts");
    }
}

#[cfg(test)]
mod gain_tests {
    use super::*;
    fn entry() -> Listing { Listing { hash: 42, name: "KERO".into(), logo: None } }
    #[test]
    fn gain_is_finite_bounded_and_does_not_invalidate_station() {
        let mut radio=Radio::default();
        radio.show(vec![entry()]);
        radio.settled=true;
        assert!(radio.set_gain(99.0));
        assert_eq!(radio.volume,6.0206);
        assert!(radio.settled);
        assert!(!radio.set_gain(f32::NAN));
        assert!(!radio.set_gain(f32::INFINITY));
        assert!(!radio.set_gain(f32::NEG_INFINITY));
        assert_eq!(radio.volume,6.0206);
        assert!(radio.set_gain(-5.0));
        assert_eq!(radio.volume,0.0);
    }
    #[test]
    fn unavailable_gain_is_retried_only_for_own_station_and_survives_stop_start() {
        let mut radio=Radio::default();
        radio.show(vec![entry()]);
        assert!(radio.set_gain(3.0));
        assert!(!radio.apply_gain_with(42,|id,db| {assert_eq!((id,db),(42,3.0));false}));
        assert!(!radio.apply_gain_with(77,|_,_|panic!("other station must never be touched")));
        assert!(radio.apply_gain_with(42,|id,db| {assert_eq!((id,db),(42,3.0));true}));
        assert!(radio.apply_gain_with(42,|_,_|panic!("no unnecessary repeated write")));
        radio.show(vec![]);
        assert!(radio.set_gain(5.0));
        assert!(!radio.apply_gain_with(42,|_,_|panic!("disabled station must not be changed")));
        radio.show(vec![entry()]);
        assert_eq!(radio.volume,5.0);
        assert!(radio.apply_gain_with(42,|id,db| {assert_eq!((id,db),(42,5.0));true}));
    }
}
