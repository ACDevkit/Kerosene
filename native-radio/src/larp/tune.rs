// Native station requests follow the game's script-priority path; adapted
// from ViceRadio 2.3.0 (AGPL-3.0-only), see SOURCES.md.
#[derive(Clone, Copy)]
struct Calls {
    body: extern "system" fn(*const [u64; 2]) -> u64,
    emitter: extern "system" fn(u64, *mut [u64; 2]) -> u8,
    priority: extern "system" fn(*mut u32, u32, u8) -> *mut u32,
    request: extern "system" fn(*mut [u64; 8], u64, u32, u32) -> *mut [u64; 8],
    change: extern "system" fn(*const [u64; 2], *const [u64; 8]),
    car_audio: extern "system" fn(u64) -> u64,
    car_request: extern "system" fn(*mut [u64; 8], u64, u32, u32, u8, u8) -> *mut [u64; 8],
    car_change: extern "system" fn(u64, *const [u64; 8], u8),
}
#[repr(C, align(16))]
struct Aligned<T>(T);

const BY_SCRIPT: u32 = 8;

fn request(calls: Calls, station: u64, vehicle: [u64; 2], turn_on: impl FnOnce()) -> bool {
    if station == 0 || vehicle == [0; 2] { return false; }
    // Play may power the radio, changing the car's audio emitter. Addon
    // selections supply a no-op instead. Resolve handles after that step.
    turn_on();
    let body = (calls.body)(&Aligned(vehicle).0);
    if body == 0 { return false; }
    let mut emitter = Aligned([0; 2]);
    let has_emitter = (calls.emitter)(body, &mut emitter.0) != 0;
    let audio = if has_emitter { 0 } else { (calls.car_audio)(body) };
    if !has_emitter && audio == 0 { return false; }
    let mut level = 0;
    (calls.priority)(&mut level, BY_SCRIPT, 1);
    let mut asked = Aligned([0; 8]);
    if has_emitter {
        (calls.request)(&mut asked.0, station, level, BY_SCRIPT);
        (calls.change)(&emitter.0, &asked.0);
    } else {
        (calls.car_request)(&mut asked.0, station, level, BY_SCRIPT, 0, 1);
        (calls.car_change)(audio, &asked.0, 0);
    }
    true
}

#[cfg(not(test))]
mod game_calls {
    use super::{Calls, request};
    use crate::larp::{Signature, memory};
    use crate::vicehook;
    const BODY: u64 = 0x0035_0170;
    const EMITTER: u64 = 0x0197_7810;
    const PRIORITY: u64 = 0x0197_70A0;
    const REQUEST: u64 = 0x0017_7370;
    const CHANGE: u64 = 0x0246_FB50;
    const CAR_AUDIO: u64 = 0x0183_B4C0;
    const CAR_REQUEST: u64 = 0x0243_2760;
    const CAR_CHANGE: u64 = 0x0173_BD90;
    const KNOWN: [Signature; 8] = [
        (BODY, [0x56, 0x48, 0x83, 0xec, 0x20, 0xe8, 0x56, 0x71]),
        (EMITTER, [0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57]),
        (PRIORITY, [0x56, 0x48, 0x83, 0xec, 0x20, 0x48, 0x89, 0xce]),
        (REQUEST, [0x48, 0x89, 0xc8, 0x48, 0x89, 0x11, 0xc7, 0x41]),
        (CHANGE, [0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57]),
        (CAR_AUDIO, [0x48, 0x85, 0xc9, 0x74, 0x3f, 0x0f, 0xb6, 0x41]),
        (CAR_REQUEST, [0x48, 0x89, 0xc8, 0x8a, 0x4c, 0x24, 0x30, 0x44]),
        (CAR_CHANGE, [0x48, 0x83, 0xec, 0x38, 0x4c, 0x8b, 0x4a, 0x10]),
    ];
    pub fn compatible() -> bool {
        if let Some((at, _)) = KNOWN.iter().find(|(at, bytes)| !memory::matches(memory::image(*at), bytes)) {
            vicehook::log(&format!("native tuning unavailable: game function {at:#x} does not match"));
            return false;
        }
        true
    }
    pub fn tune(station: u64, vehicle: [u64; 2], turn_on: impl FnOnce()) -> bool {
        // Check again before dispatching the game's request.
        if !compatible() { return false; }
        let calls = Calls {
            body: memory::game(BODY), emitter: memory::game(EMITTER),
            priority: memory::game(PRIORITY), request: memory::game(REQUEST),
            change: memory::game(CHANGE), car_audio: memory::game(CAR_AUDIO),
            car_request: memory::game(CAR_REQUEST), car_change: memory::game(CAR_CHANGE),
        };
        let ok = request(calls, station, vehicle, turn_on);
        vicehook::log(if ok { "native station tune requested" } else { "native tuning refused: no usable vehicle radio" });
        ok
    }
}
#[cfg(not(test))]
pub use game_calls::{compatible, tune};

#[cfg(test)]
mod tests {
    use super::*;
    use std::cell::{Cell, RefCell};
    thread_local! {
        static PATH: Cell<u8> = const { Cell::new(0) };
        static CALLS: RefCell<Vec<&'static str>> = const { RefCell::new(Vec::new()) };
    }
    fn note(s: &'static str) { CALLS.with(|c| c.borrow_mut().push(s)); }
    extern "system" fn body(vehicle: *const [u64; 2]) -> u64 {
        assert_eq!(unsafe { *vehicle }, [11, 22]);
        assert_eq!(vehicle as usize % 16, 0);
        note("body");
        if PATH.get() == 0 { 0 } else { 33 }
    }
    extern "system" fn emitter(body: u64, out: *mut [u64; 2]) -> u8 {
        assert_eq!(body, 33);
        assert_eq!(out as usize % 16, 0);
        note("emitter");
        unsafe { *out = [44, 55] };
        u8::from(PATH.get() == 1)
    }
    extern "system" fn priority(level: *mut u32, kind: u32, flag: u8) -> *mut u32 {
        assert_eq!((kind, flag), (8, 1));
        note("priority");
        unsafe { *level = 7 };
        level
    }
    extern "system" fn req(out: *mut [u64; 8], station: u64, level: u32, kind: u32) -> *mut [u64; 8] {
        assert_eq!((station, level, kind), (66, 7, 8));
        assert_eq!(out as usize % 16, 0);
        note("request");
        unsafe { (*out)[0] = station };
        out
    }
    extern "system" fn change(emitter: *const [u64; 2], req: *const [u64; 8]) {
        assert_eq!(unsafe { *emitter }, [44, 55]);
        assert_eq!(unsafe { (*req)[0] }, 66);
        note("change");
    }
    extern "system" fn car_audio(body: u64) -> u64 {
        assert_eq!(body, 33);
        note("car_audio");
        if PATH.get() == 2 { 77 } else { 0 }
    }
    extern "system" fn car_req(out: *mut [u64; 8], station: u64, level: u32, kind: u32, a: u8, b: u8) -> *mut [u64; 8] {
        assert_eq!((a, b), (0, 1));
        note("car_request");
        req(out, station, level, kind)
    }
    extern "system" fn car_change(audio: u64, req: *const [u64; 8], flag: u8) {
        assert_eq!((audio, flag), (77, 0));
        assert_eq!(unsafe { (*req)[0] }, 66);
        note("car_change");
    }
    const FAKE: Calls = Calls { body, emitter, priority, request: req, change, car_audio, car_request: car_req, car_change };
    fn run(path: u8, station: u64, vehicle: [u64; 2]) -> (bool, Vec<&'static str>) {
        PATH.set(path);
        CALLS.with(|c| c.borrow_mut().clear());
        let ok = request(FAKE, station, vehicle, || note("turn_on"));
        (ok, CALLS.with(|c| c.borrow().clone()))
    }
    #[test]
    fn exact_script_priority_request_for_native_station() {
        assert_eq!(run(1, 66, [11, 22]), (true, vec!["turn_on", "body", "emitter", "priority", "request", "change"]));
    }
    #[test]
    fn native_car_audio_fallback_and_no_radio() {
        assert_eq!(run(2, 66, [11, 22]), (true, vec!["turn_on", "body", "emitter", "car_audio", "priority", "car_request", "request", "car_change"]));
        assert_eq!(run(3, 66, [11, 22]), (false, vec!["turn_on", "body", "emitter", "car_audio"]));
        assert_eq!(run(0, 66, [11, 22]), (false, vec!["turn_on", "body"]));
    }
    #[test]
    fn invalid_station_or_vehicle_never_reaches_game() {
        assert_eq!(run(1, 0, [11, 22]), (false, vec![]));
        assert_eq!(run(1, 66, [0, 0]), (false, vec![]));
    }
}
