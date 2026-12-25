// The Windows side of compat.h, ucontext.h, sys/mman.h and dlfcn.h (built without the simulator's stand-in windows.h).
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <fcntl.h>
#include <io.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <direct.h>
#include "ucontext.h"
#include "sys/mman.h"

namespace {
struct Start {
    Start() {  // files byte for byte as on Linux
        _set_fmode(_O_BINARY);
        _setmode(_fileno(stdout), _O_BINARY);
        _setmode(_fileno(stderr), _O_BINARY);
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);  // a crash ends the run, no window
    }
} g_start;
VOID CALLBACK fiberMain(void* p) {
    ucontext_t* c = static_cast<ucontext_t*>(p);
    c->fn();
    if (c->uc_link && c->uc_link->fiber) SwitchToFiber(c->uc_link->fiber);
    ExitProcess(97);
}
}  // namespace

int getcontext(ucontext_t* c) { c->fiber = nullptr; return 0; }
void makecontext(ucontext_t* c, void (*fn)(), int, ...) {
    c->fn = fn;
    const SIZE_T size = c->uc_stack.ss_size < (1u << 20) ? (1u << 20) : c->uc_stack.ss_size;
    c->fiber = CreateFiberEx(64 * 1024, size, FIBER_FLAG_FLOAT_SWITCH, &fiberMain, c);
    if (!c->fiber) { fprintf(stderr, "no fiber (%lu)\n", GetLastError()); ExitProcess(98); }
}
int swapcontext(ucontext_t* from, const ucontext_t* to) {
    if (!IsThreadAFiber()) ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH);
    from->fiber = GetCurrentFiber();
    SwitchToFiber(to->fiber);
    return 0;
}

void* mmap(void*, size_t len, int, int, int, long long) {
    void* p = VirtualAlloc(nullptr, len, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    return p ? p : MAP_FAILED;
}
int munmap(void* p, size_t) { return VirtualFree(p, 0, MEM_RELEASE) ? 0 : -1; }

void* dlopen(const char* path, int) { return reinterpret_cast<void*>(LoadLibraryA(path)); }
void* dlsym(void* lib, const char* name) { return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(lib), name)); }
const char* dlerror() { static char b[40]; snprintf(b, sizeof b, "error %lu", GetLastError()); return b; }
int dlclose(void* lib) { return FreeLibrary(static_cast<HMODULE>(lib)) ? 0 : -1; }

int compat_mkdir(const char* path) { return _mkdir(path); }
int compat_rename(const char* from, const char* to) { return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) ? 0 : -1; }
int compat_stat(const char* path, struct stat* out) {
    std::string p = path;
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\') && p[p.size() - 2] != ':') p.pop_back();
    return stat(p.c_str(), out);
}
int setenv(const char* name, const char* value, int overwrite) {
    if (!overwrite && getenv(name)) return 0;
    return _putenv_s(name, value);
}
int unsetenv(const char* name) { return _putenv_s(name, ""); }

#include <map>
namespace {
struct Mem { char** buf; size_t* len; };
std::map<FILE*, Mem>& mems() { static std::map<FILE*, Mem> m; return m; }
}  // namespace
FILE* open_memstream(char** buf, size_t* len) {
    static int n = 0;
    char name[80];
    snprintf(name, sizeof name, "simtmp/mem_%lu_%d", GetCurrentProcessId(), ++n);
    FILE* f = fopen(name, "w+bTD");  // T: kept in memory while it can be; D: gone when closed
    if (f) mems()[f] = Mem{buf, len};
    return f;
}
int compat_fclose(FILE* f) {
    auto it = mems().find(f);
    if (it != mems().end()) {
        fflush(f);
        const long n = ftell(f);
        char* b = static_cast<char*>(malloc(size_t(n) + 1));
        rewind(f);
        const size_t got = fread(b, 1, size_t(n), f);
        b[got] = 0;
        *it->second.buf = b;
        *it->second.len = got;
        mems().erase(it);
    }
    return fclose(f);
}
void* aligned_alloc(size_t, size_t size) { return VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); }
