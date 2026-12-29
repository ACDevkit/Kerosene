//! A game thread may have read a deck's vtable just before reload. Its address
//! must remain callable even after the ASI is gone. These tiny Windows x64
//! gates live in process-owned memory, not in the ASI. A closed gate forwards
//! to the original game method; a live gate counts admission before reading
//! the callback. A separate thread retains the ASI until admitted calls return.
use super::memory::allocate_code;
use std::ffi::c_void;
use std::mem::offset_of;
use std::sync::atomic::{AtomicU32, AtomicU64, Ordering};

#[repr(C)]
struct Thunk {
    target: AtomicU64,
    original: u64,
    busy: AtomicU32,
    function: [u32; 3], // RUNTIME_FUNCTION
    unwind: [u8; 8],
    code: [u8; 64],
}

#[derive(Clone, Copy)]
pub struct Gate(u64);
impl Gate {
    pub fn new(original: u64, target: u64) -> Option<Self> {
        if original == 0 || target == 0 { return None; }
        let address = allocate_code(size_of::<Thunk>())?;
        let mut code = Vec::new();
        // RIP-relative operands refer to the persistent data next to the code.
        let rip = |code: &mut Vec<u8>, opcode: &[u8], field: usize| {
            code.extend_from_slice(opcode);
            let next = offset_of!(Thunk, code) + code.len() + 4;
            code.extend_from_slice(&((field as i64 - next as i64) as i32).to_le_bytes());
        };
        code.extend_from_slice(&[0x48, 0x83, 0xec, 0x28]); // sub rsp, 28h (shadow space + alignment)
        rip(&mut code, &[0xf0, 0xff, 0x05], offset_of!(Thunk, busy)); // lock inc dword [busy]
        rip(&mut code, &[0x48, 0x8b, 0x05], offset_of!(Thunk, target)); // mov rax, [target]
        code.extend_from_slice(&[0x48, 0x85, 0xc0, 0x74, 0]); // test rax,rax; jz closed
        let branch = code.len() - 1;
        code.extend_from_slice(&[0xff, 0xd0]); // call rax; rcx unchanged
        rip(&mut code, &[0xf0, 0xff, 0x0d], offset_of!(Thunk, busy)); // lock dec dword [busy]
        code.extend_from_slice(&[0x48, 0x83, 0xc4, 0x28, 0xc3]); // add rsp,28h; ret (eax unchanged)
        code[branch] = (code.len() - branch - 1) as u8;
        // Closed callers never enter the ASI. Disarm before counting down, and
        // tail-call the game method so the return address remains the game's.
        rip(&mut code, &[0xf0, 0xff, 0x0d], offset_of!(Thunk, busy));
        code.extend_from_slice(&[0x48, 0x83, 0xc4, 0x28]);
        rip(&mut code, &[0xff, 0x25], offset_of!(Thunk, original)); // jmp [original]
        let mut bytes = [0u8; 64];
        bytes[..code.len()].copy_from_slice(&code);
        let thunk = Thunk {
            target: AtomicU64::new(target), original, busy: AtomicU32::new(0),
            function: [offset_of!(Thunk, code) as u32, (offset_of!(Thunk, code) + code.len()) as u32, offset_of!(Thunk, unwind) as u32],
            // Version 1, 4-byte prologue, one UWOP_ALLOC_SMALL (40 bytes).
            unwind: [1, 4, 1, 0, 4, 0x42, 0, 0], code: bytes,
        };
        unsafe {
            let ptr = address as *mut Thunk;
            ptr.write(thunk);
            if RtlAddFunctionTable(std::ptr::addr_of_mut!((*ptr).function).cast(), 1, address) == 0 { return None; }
            if FlushInstructionCache(GetCurrentProcess(), (*ptr).code.as_ptr().cast(), code.len()) == 0 { return None; }
        }
        Some(Self(address))
    }
    fn data(self) -> &'static Thunk { unsafe { &*(self.0 as *const Thunk) } }
    pub fn entry(self) -> u64 { self.0 + offset_of!(Thunk, code) as u64 }
    pub fn close(self) { self.data().target.store(0, Ordering::SeqCst); }
    pub fn idle(self) -> bool { self.data().busy.load(Ordering::SeqCst) == 0 }
}

struct Reaper { event: u64, module: u64, gates: [Gate; 3] }
static EVENT: AtomicU64 = AtomicU64::new(0);

pub fn retain(gates: [Gate; 3]) -> bool {
    unsafe {
        let mut module = std::ptr::null_mut();
        if GetModuleHandleExW(4, reap as *const () as *const u16, &mut module) == 0 { return false; }
        let event = CreateEventW(std::ptr::null_mut(), 1, 0, std::ptr::null());
        if event.is_null() { FreeLibrary(module); return false; }
        let context = Box::into_raw(Box::new(Reaper { event: event as u64, module: module as u64, gates }));
        let thread = CreateThread(std::ptr::null_mut(), 0, reap, context.cast(), 0, std::ptr::null_mut());
        if thread.is_null() {
            drop(Box::from_raw(context)); CloseHandle(event); FreeLibrary(module); return false;
        }
        CloseHandle(thread);
        EVENT.store(event as u64, Ordering::Release);
    }
    true
}

pub fn release_when_idle() {
    let event = EVENT.swap(0, Ordering::AcqRel);
    if event != 0 { unsafe { SetEvent(event as *mut c_void); } }
}

unsafe extern "system" fn reap(context: *mut c_void) -> u32 {
    let context = unsafe { Box::from_raw(context as *mut Reaper) };
    unsafe { WaitForSingleObject(context.event as *mut c_void, u32::MAX); }
    while context.gates.iter().any(|gate| !gate.idle()) { unsafe { Sleep(1); } }
    let module = context.module as *mut c_void;
    unsafe { CloseHandle(context.event as *mut c_void); }
    drop(context);
    unsafe { FreeLibraryAndExitThread(module, 0) }
}

#[link(name = "kernel32")]
unsafe extern "system" {
    fn RtlAddFunctionTable(table: *mut u32, count: u32, base: u64) -> u8;
    fn FlushInstructionCache(process: *mut c_void, addr: *const c_void, size: usize) -> i32;
    fn GetCurrentProcess() -> *mut c_void;
    fn GetModuleHandleExW(flags: u32, address: *const u16, module: *mut *mut c_void) -> i32;
    fn FreeLibrary(module: *mut c_void) -> i32;
    fn FreeLibraryAndExitThread(module: *mut c_void, code: u32) -> !;
    fn CreateEventW(attrs: *mut c_void, manual: i32, initial: i32, name: *const u16) -> *mut c_void;
    fn CreateThread(attrs: *mut c_void, stack: usize, start: unsafe extern "system" fn(*mut c_void) -> u32, arg: *mut c_void, flags: u32, id: *mut u32) -> *mut c_void;
    fn CloseHandle(handle: *mut c_void) -> i32;
    fn SetEvent(handle: *mut c_void) -> i32;
    fn WaitForSingleObject(handle: *mut c_void, timeout: u32) -> u32;
    fn Sleep(ms: u32);
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::atomic::AtomicBool;
    use std::time::{Duration, Instant};
    static ENTERED: AtomicBool = AtomicBool::new(false);
    static RELEASE: AtomicBool = AtomicBool::new(false);
    extern "system" fn original(arg: u64) -> i32 { arg as i32 + 10 }
    extern "system" fn active(arg: u64) -> i32 {
        ENTERED.store(true, Ordering::SeqCst);
        while !RELEASE.load(Ordering::SeqCst) { std::thread::yield_now(); }
        arg as i32 + 20
    }
    #[test]
    fn cached_gate_stays_safe_while_an_admitted_callback_finishes() {
        let gate = Gate::new(original as *const () as u64, active as *const () as u64).unwrap();
        let call: extern "system" fn(u64) -> i32 = unsafe { std::mem::transmute(gate.entry()) };
        let pending = std::thread::spawn(move || call(3));
        let deadline = Instant::now() + Duration::from_secs(2);
        while !ENTERED.load(Ordering::SeqCst) && Instant::now() < deadline { std::thread::yield_now(); }
        let entered = ENTERED.load(Ordering::SeqCst);
        gate.close();
        let still_admitted = !gate.idle();
        let fallback = call(3); // simulated stale vtable lookup after close
        RELEASE.store(true, Ordering::SeqCst);
        assert_eq!(pending.join().unwrap(), 23);
        assert!(entered && still_admitted);
        assert_eq!(fallback, 13);
        assert!(gate.idle());
        assert_eq!(call(7), 17);
    }
}
