mod block;
mod callback;
mod hash;
mod info;
mod memory;
mod radio;
mod ring;
mod sound;
mod text;
mod titles;
mod tune;
mod vise;

use std::sync::atomic::{AtomicU32, Ordering};

use crate::vicehook;

type Signature = (u64, [u8; 8]);

static INFLIGHT: AtomicU32 = AtomicU32::new(0);

pub fn probe(base: u64) -> bool {
    if base == 0 { return false; }
    memory::set_base(base);
    let known = radio::KNOWN.iter().chain(&sound::KNOWN).chain(&titles::KNOWN);
    if let Some((at, _)) = known
        .clone()
        .find(|(at, code)| !memory::matches(memory::image(*at), code))
    {
        vicehook::log(&format!(
            "the game function at {at:#x} does not match this game build: no station"
        ));
        return false;
    }
    #[cfg(not(test))]
    if !tune::compatible() || !info::compatible() {
        vicehook::log("native radio: tuning or logo layout is unsupported");
        return false;
    }
    true
}
pub fn install(base: u64, source: Source) -> bool {
    if !probe(base) { return false; }
    sound::set_source(source);
    sound::install_callbacks()
}

pub fn close_callbacks() { sound::close_callbacks(); }

pub fn uninstall() {
    close_callbacks();
    vise::clear_texts();
    callback::release_when_idle();
}

fn called_by_game<R>(run: impl FnOnce() -> R) -> R {
    INFLIGHT.fetch_add(1, Ordering::SeqCst);
    let result = run();
    INFLIGHT.fetch_sub(1, Ordering::SeqCst);
    result
}

pub use radio::{Listing, Radio};
pub use sound::Source;
#[cfg(not(test))]
pub use tune::tune;
#[cfg(not(test))]
pub use ring::FRAMES as MIXER_FRAMES;

#[cfg(test)]
mod lifecycle_tests {
    use super::*;
    use std::sync::mpsc;
    use std::time::{Duration, Instant};

    #[test]
    fn uninstall_does_not_wait_for_an_active_game_callback() {
        let (entered, ready) = mpsc::channel();
        let callback = std::thread::spawn(move || called_by_game(|| {
            entered.send(()).unwrap();
            std::thread::sleep(Duration::from_millis(300));
        }));
        ready.recv().unwrap();
        let start = Instant::now();
        uninstall();
        assert!(start.elapsed() < Duration::from_millis(150), "unload waited for a live callback");
        callback.join().unwrap();
    }
}
