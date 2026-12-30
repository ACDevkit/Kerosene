// The native capture-aware trampoline source. Build with MSVC:
// cl /nologo /c /O1 /GS- /Gy /Oi- /DKEROSENE_NATIVE_CAPTURE stub_exec_test.c
// Its .text$natCaptureUpdate has no relocations and is embedded in src/pads.cpp.
#ifdef KEROSENE_NATIVE_CAPTURE
typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef struct {
  u8* pad;
  u64 at;
  u32 was, given, passed, owed, late, used;
  u64 from[16], letGo[16], over[16];
} Pad;
typedef struct {
  void (*orig)(u8*);
  volatile u64 until;
  u64 (*now)(void);
  volatile u32 keep;
  u32 magic;
  volatile u64 injUntil;
  volatile float injLT, injRT;
  volatile u64 zeroUntil, zeroRUntil;
  volatile u32 gkeep, orBits;
  volatile u64 orUntil, gUntil, zeroTUntil;
  volatile u64 seenAt;
  u8* volatile active;
  volatile u32 seen;
  u32 bits[16];
  volatile u32 combo;
  Pad pads[4];
  volatile u32* capture;
  volatile u32 padEpoch[4];
  volatile u32 guardEpoch;
  volatile u32 generation, padGeneration[4];
} NatCapture;
#define THERE(p) (*(volatile u8*)((p) + 0x45C))
#define BUTTONS(p) (*(volatile u32*)((p) + 0x30))
#define PRESSED(p) (*(volatile u32*)((p) + 0x4A8))
#define VALUE(p, n) (((volatile u32*)((p) + 0x48))[n])
#define STICK(p, n) (((volatile u32*)((p) + 0x38))[n])
#define PAIR(b) ((b) & ((b) - 1))

void natCaptureUpdate(u8* pad) {
  NatCapture* volatile at = (NatCapture*)0x1122334455667788ull;
  NatCapture* d = at;
  Pad* p = d->pads;
  u64 now;
  u32 was, is, raw = 0, keep = ~0u, guard = ~0u, add = 0, asked, combo = 0, ended, on, n, index;
  u32 epoch = 0, allow = 1, passed, generation;
  volatile u32* capture;
  d->orig(pad);
  for (index = 0; index < 3 && p->pad != pad && p->pad; ++index) ++p;
  if (THERE(pad) != 1) {
    if (p->pad == pad) p->at = 0;
    return;
  }
  now = d->now();
  if (p->pad != pad || now - p->at > 300)
    p->pad = pad, p->was = p->given = p->passed = p->owed = p->late = p->used = 0;
  p->at = now;
  was = is = BUTTONS(pad);
  for (n = 2; n < 16; ++n)
    if (was >> n & 1) raw |= d->bits[n];
  if (raw || !d->active) d->active = pad;
  if (d->active == pad) d->seen = raw, d->seenAt = now;
  generation = d->generation;
  capture = d->capture;
  if (capture) {
    epoch = *capture;
    allow = !(epoch & 1) && epoch == d->guardEpoch;
  }
  if ((capture && ((epoch & 1) || d->padEpoch[index] != epoch)) ||
      d->padGeneration[index] != generation) {
    p->owed = p->late = 0;
    p->was = raw;
    p->given &= raw;
    p->passed &= raw;
    p->used &= raw;
  }
  d->padEpoch[index] = epoch;
  d->padGeneration[index] = generation;
  if (now < d->until) keep = d->keep;
  if (now < d->gUntil) {
    guard = d->gkeep;
    combo = (raw | p->was) & d->combo;
    if (allow && now < d->orUntil) add = d->orBits;
  }
  for (n = 0; n < 4 && !PAIR(combo); ++n) {
    const Pad* o = &d->pads[n];
    if (o != p && now - o->at <= 300 && PAIR(o->was & d->combo)) combo = 0;
  }
  p->used |= combo;
  p->passed &= ~combo;
  asked = add;
  add &= ~p->used;
  ended = 0;
  for (n = 2; n < 16; ++n) {
    const u32 bit = d->bits[n];
    if (raw & ~p->was & bit) {
      p->from[n] = now;
      p->given &= ~bit, p->passed &= ~bit, p->owed &= ~bit;
    }
    if (p->late & bit && (now >= p->over[n] || !(asked & bit))) p->late &= ~bit, ended |= bit;
    if (p->was & ~raw & bit) {
      p->letGo[n] = now;
      if (allow && !((p->given | p->used) & bit)) p->owed |= bit;
      else if (add & bit && now < p->from[n] + 60) p->late |= bit, p->over[n] = p->from[n] + 60;
      p->given &= ~bit, p->passed &= ~bit;
    }
    if (p->owed & bit) {
      u64 tap = p->letGo[n] - p->from[n];
      if (now - p->letGo[n] > 300) p->owed &= ~bit;
      else if (add & ~p->late & ~ended & bit) {
        if (tap < 60) tap = 60;
        p->owed &= ~bit, p->late |= bit, p->over[n] = now + tap;
      }
    }
  }
  p->was = raw;
  p->used &= raw;
  add &= ~p->late & ~ended;
  passed = p->passed;
  p->passed |= raw & add;
  p->given |= raw & ((keep & guard) | p->passed);
  on = (raw & ((keep & (guard | p->passed)) | add)) | p->late;
  if ((capture && *capture != epoch) || d->generation != generation) {
    p->owed = p->late = 0;
    p->passed = passed;
    p->given &= ~raw;
    p->given |= raw & ((keep & guard) | passed);
    on = raw & keep & (guard | passed);
  }
  for (n = 2; n < 16; ++n) {
    const u32 bit = d->bits[n], one = 1u << n;
    if (!bit || !(on & bit) == !(was & one)) continue;
    is ^= one;
    VALUE(pad, n) = on & bit ? 0x3F800000u : 0;
  }
  if (is != was) PRESSED(pad) = BUTTONS(pad) = is;
  if (now < d->zeroUntil) VALUE(pad, 0) = VALUE(pad, 1) = STICK(pad, 0) = STICK(pad, 1) = 0;
  if (now < d->zeroRUntil) STICK(pad, 2) = STICK(pad, 3) = 0;
  if (now < d->zeroTUntil) VALUE(pad, 0) = VALUE(pad, 1) = 0;
}

#else
// Execute the exact GameInput stub from src/pads.cpp on x64 Linux (gcc, ms_abi).
// gcc -O1 -o stub_exec_test stub_exec_test.c && ./stub_exec_test
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

typedef struct { uint32_t buttons; float lt, rt, lx, ly, rx, ry; } St;
typedef struct {
  void* orig; volatile uint64_t until; void* now; uint32_t keep, magic;
  volatile uint64_t injUntil; float injLT, injRT;
  volatile uint64_t zeroUntil, zeroRUntil; volatile uint32_t gkeep, orBits;
  volatile uint64_t orUntil, gUntil, zeroTUntil;
  volatile uint32_t* capture; volatile uint32_t guardEpoch, injectEpoch, capturePad;
} D;
static uint64_t T = 1000;
static uint32_t RAW = 0;
__attribute__((ms_abi)) static int orig(void* self, St* o) {
  (void)self;
  if (o) { o->buttons = RAW; o->lt = 0.5f; o->rt = 0.25f; o->lx = 0.3f; }
  return 1;
}
__attribute__((ms_abi)) static uint64_t nowf(void) { return T; }
typedef __attribute__((ms_abi)) int (*Fn)(void*, St*);
int main(void) {
  FILE* in = fopen("../../src/pads.cpp", "rb");
  if (!in) in = fopen("src/pads.cpp", "rb");
  if (!in) { puts("cannot open src/pads.cpp"); return 1; }
  char line[512]; int found = 0; unsigned char code[1024]; size_t len = 0;
  while (fgets(line, sizeof line, in)) {
    if (!found) { if (strstr(line, "const unsigned char kStub[] = {")) found = 1; continue; }
    if (strstr(line, "};")) break;
    for (char* p = line; (p = strstr(p, "0x")); p += 2) {
      if (len == sizeof code) { fclose(in); return 1; }
      code[len++] = (unsigned char)strtoul(p, 0, 16);
    }
  }
  fclose(in);
  if (len < 123) { puts("cannot read kStub"); return 1; }
  D d; memset(&d, 0, sizeof d); d.orig = (void*)orig; d.now = (void*)nowf; d.keep = ~0u; d.gkeep = ~0u;
  unsigned char* m = mmap(0, 4096, PROT_READ|PROT_WRITE|PROT_EXEC, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
  if (m == MAP_FAILED) return 1;
  memcpy(m, code, len); void* dp = &d;
  memcpy(m+11,&dp,8); memcpy(m+43,&dp,8); memcpy(m+101,&dp,8); memcpy(m+115,&dp,8);
  Fn f = (Fn)m; St s; int fails = 0;
#define CHK(c, msg) do { if (!(c)) { printf("FAIL %s\n", msg); ++fails; } else printf("ok   %s\n", msg); } while (0)
  RAW = 0x804; f(0,&s); CHK(s.buttons == 0x804 && s.lt == 0.5f, "pass-through");
  d.gkeep = ~0x900u; d.gUntil = 1250; f(0,&s); CHK(s.buttons == 0x4, "guard hides buttons");
  d.orBits = 0x800; d.orUntil = 1500; f(0,&s); CHK(s.buttons == 0x804, "guard replay");
  T = 1250; f(0,&s); CHK(s.buttons == 0x804, "guard lapses");
  T = 1000; d.gUntil = 0; d.zeroTUntil = 1500; f(0,&s);
  CHK(s.lt == 0 && s.rt == 0 && s.lx == 0.3f, "triggers-only zeroing preserves stick");
  d.zeroTUntil = 0; d.gUntil = d.orUntil = 1500; d.orBits = 0x800;
  volatile uint32_t epoch = 0; d.capture = &epoch; d.capturePad = 1; d.guardEpoch = 0;
  RAW = 0; f(0,&s); CHK(s.buttons == 0x800, "guard replay before capture");
  epoch = 1; f(0,&s); CHK(s.buttons == 0 && s.lt == 0, "capture suppresses reading");
  epoch = 2; f(0,&s); CHK(s.buttons == 0, "replay remains stale after capture");
  d.capturePad = 0; d.injUntil = 1500; d.injRT = 1; d.injectEpoch = 2;
  RAW = 0x10; epoch = 3; f(0,&s); CHK(s.buttons == 0x10 && s.rt == 0.25f, "raw pass-through during capture");
  epoch = 4; f(0,&s); CHK(s.buttons == 0x10 && s.rt == 0.25f, "injection remains stale");
  CHK(f(0,0) == 1, "null output");
  munmap(m, 4096);
  printf("%d failed\n", fails); return fails;
}
#endif
