use super::hash::name_hash;
use super::vise;

const FIRST_ID: u32 = 1_896_746_000;

pub fn show_song(id: u32, title: &str, artist: &str) -> bool {
    vise::set_text(name_hash(&format!("{id}S")), title) && vise::set_text(name_hash(&format!("{id}A")), artist)
}

// Empty and playing must never share IDs. A title followed by OFF then ON
// previously restored the same artist key even though a different file played.
// One KERO station. Claim pairs lazily, bounded even when the folder is replaced.
const MAX_SONGS: usize = 1024;
#[derive(Default)]
pub struct SongIds {
    entries: Vec<(String, String)>,
    replace: usize,
}

pub fn empty_id(station: u32) -> u32 {
    FIRST_ID + station * (MAX_SONGS as u32 + 1)
}

impl SongIds {
    pub fn id(&mut self, station: u32, shown: u32, title: &str, artist: &str) -> u32 {
        let blank = empty_id(station);
        if title.trim().is_empty() && artist.trim().is_empty() {
            return blank;
        }
        let base = blank + 1;
        if let Some(at) = self.entries.iter().position(|(t, a)| t == title && a == artist) {
            return base + at as u32;
        }
        let pair = (title.to_owned(), artist.to_owned());
        if self.entries.len() < MAX_SONGS {
            self.entries.push(pair);
            return blank + self.entries.len() as u32;
        }
        // Never change a pair under the currently displayed entry.
        if base + self.replace as u32 == shown {
            self.replace = (self.replace + 1) % MAX_SONGS;
        }
        let at = self.replace;
        self.entries[at] = pair;
        self.replace = (at + 1) % MAX_SONGS;
        base + at as u32
    }
}

pub fn show_name(station: u32, name: &str) -> bool {
    vise::set_text(name_label(station), name)
}

pub fn name_label(station: u32) -> u32 {
    name_hash(&format!("{}N", FIRST_ID + 2 * station))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn artist_cache_is_not_reused_after_switching_radio_off_and_on() {
        let mut ids = SongIds::default();
        let mut shown = empty_id(0);
        let mut artist_cache = std::collections::HashMap::new();
        for artist in ["A", "B", "C", "D", "E", "F"] {
            shown = ids.id(0, shown, "", ""); // off
            assert_eq!(shown, empty_id(0));
            shown = ids.id(0, shown, "Same title", artist); // next song
            let rendered = artist_cache.entry(name_hash(&format!("{shown}A"))).or_insert(artist);
            assert_eq!(*rendered, artist, "stale artist label on the next audible song");
        }
        assert_eq!(ids.id(0, shown, "Same title", "A"), empty_id(0) + 1);
        assert_eq!(ids.id(0, shown, " ", " "), empty_id(0));
        assert_eq!(ids.entries.len(), 6);
    }

    #[test]
    fn bounded_and_unique_native_labels() {
        let mut ids = SongIds::default();
        let mut hashes = std::collections::HashSet::from([0, name_label(0)]);
        let mut shown = empty_id(0);
        for id in empty_id(0)..empty_id(1) {
            for suffix in ["A", "S"] {
                assert!(hashes.insert(name_hash(&format!("{id}{suffix}"))));
            }
        }
        for n in 0..MAX_SONGS * 3 {
            let id = ids.id(0, shown, &n.to_string(), "artist");
            assert!(id > empty_id(0) && id < empty_id(1));
            assert_ne!(id, shown);
            assert_eq!(ids.id(0, id, &n.to_string(), "artist"), id);
            shown = id;
        }
        assert_eq!(ids.entries.len(), MAX_SONGS);
    }
}
