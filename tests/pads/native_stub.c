// The source of kNatButtonCode, kNatTriggerCode, kNatLeftCode and kNatRightCode in src/pads.cpp (the native pads: a layer
// without GameInput). Each function is compiled by itself, position independent, and its bytes are kept in pads.cpp;
// tests\pads\pads_test.cpp runs those bytes.
//   clang-cl /nologo /c /O1 /GS- /Gy /Oi- native_stub.c     then the bytes of the functions (no relocations allowed)
// They stand in front of the game's functions, run on its input thread and must outlive Kerosene.asi (a thread can still be
// in one when it's unloaded), so they call nothing but what their data block points at. 0x1122334455667788 is where that
// block's address goes.
typedef unsigned int u32;
typedef unsigned long long u64;
long _InterlockedOr(long volatile*, long);
long _InterlockedAnd(long volatile*, long);
#pragma intrinsic(_InterlockedOr, _InterlockedAnd)

typedef struct {
    // As StubData, which the rest of pads.cpp writes.
    void* unused;
    volatile u64 until;
    u64 (*now)(void);
    volatile u32 keep;
    u32 magic;
    volatile u64 injUntil;
    volatile float injLT, injRT;
    volatile u64 zeroUntil, zeroRUntil;
    volatile u32 gkeep, orBits;
    volatile u64 orUntil, gUntil;
    // The native pads' own.
    void* orig[4];          // +88  the game's button, trigger, left and right stick (past the hook)
    volatile u64 seenAt;    // +120 when the layer last handed a button over
    volatile long seen;     // +128 the buttons it holds, before the filter (GameInput's bits)
    u32 bits[16];           // +132 the game's button numbers as GameInput's bits
} Nat;
typedef void (*ButtonFn)(void* pad, u32 number, u32 pressed);
typedef void (*TriggerFn)(void* pad, u32 which, float pull, float rest, float end);
typedef void (*StickFn)(void* pad, float x, float y);

// The GameInput stub's rules, in its order. A button Kerosene doesn't know, or one that isn't changed: as the layer has it.
void natButton(void* pad, u32 number, u32 pressed) {
    Nat* volatile at = (Nat*)0x1122334455667788ull;  // volatile: one copy of the address in the code
    Nat* d = at;
    const u32 bit = number < 16 ? d->bits[number] : 0;
    if (bit) {
        const u64 now = d->now();
        const int was = pressed != 0;
        int down = was;
        if (was) _InterlockedOr(&d->seen, (long)bit);
        else _InterlockedAnd(&d->seen, ~(long)bit);
        d->seenAt = now;
        if (now < d->until && !(d->keep & bit)) down = 0;
        if (now < d->gUntil) {
            if (!(d->gkeep & bit)) down = 0;
            if (now < d->orUntil && (d->orBits & bit)) down = 1;
        }
        if (down != was) pressed = (u32)down;
    }
    ((ButtonFn)d->orig[0])(pad, number, pressed);
}
void natTrigger(void* pad, u32 which, float pull, float rest, float end) {
    Nat* volatile at = (Nat*)0x1122334455667788ull;
    Nat* d = at;
    if (d->now() < d->zeroUntil) pull = 0.0f;
    ((TriggerFn)d->orig[1])(pad, which, pull, rest, end);
}
void natLeft(void* pad, float x, float y) {
    Nat* volatile at = (Nat*)0x1122334455667788ull;
    Nat* d = at;
    if (d->now() < d->zeroUntil) x = y = 0.0f;
    ((StickFn)d->orig[2])(pad, x, y);
}
void natRight(void* pad, float x, float y) {
    Nat* volatile at = (Nat*)0x1122334455667788ull;
    Nat* d = at;
    if (d->now() < d->zeroRUntil) x = y = 0.0f;
    ((StickFn)d->orig[3])(pad, x, y);
}
