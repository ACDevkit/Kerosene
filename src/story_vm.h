// Kerosene - calls into the story script's VM (Xbox Series 1.0.2.1 / build 1794606036 only).
// Shared by Wardrobe Anywhere (native_wardrobe.cpp, Solilord's #206) and Make It My Personal Vehicle
// (personal_vehicle.cpp). The offsets are internal to this build, not public SDK entry points; the script-call
// entry's bytes are checked before any call. Windows (MSVC) only: it reads the TLS slots and guards each call with
// SEH, which the Linux simulator can't build.
#pragma once

#if defined(_WIN32) && defined(_MSC_VER)
#include <cstdint>
#include <initializer_list>
#include <vector>
#include <windows.h>

namespace storyVm {
constexpr uint32_t kBuild = 1794606036;
constexpr uint32_t kShared = 0x08D17348;       // the shared script library the story imports
constexpr uint32_t kSharedStory = 0xC3607FD5;  // the story's own library (its services object)
constexpr uint64_t kObjectTypeMask = 0x00FFFFFFFFFFFFFFull;
constexpr uintptr_t kScriptCall = 0x3DE1F10;

template <typename T> T read(uintptr_t address) {
    T value{};
    if (address && !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                                      &value, sizeof(value), nullptr)) return {};
    return value;
}

// The program `name` among `root`'s imports (or `root` itself), 0 when it isn't there.
uintptr_t importProgram(uintptr_t root, uint32_t name);

struct Context { uintptr_t thread = 0, shared = 0, root = 0; };
// The story script's thread, found through this thread's TLS slots; all zero when the story isn't running.
Context current();

uintptr_t allocation(uintptr_t ptr);  // the start of the allocation `ptr` is in
// Type `index` of `program` when its hash is `hash`, 0 otherwise.
uintptr_t typeRecord(uintptr_t program, uint32_t index, uint64_t hash);
// Whether the script object at `object` is of type `index` of the program named `program` (its first word, flags masked).
bool isType(uintptr_t object, uint32_t program, uint32_t index);

struct HeapScan {
    std::vector<uintptr_t> objects;  // every object of one of the types, in heap order
    bool complete = false;           // false: the 32 MB budget ran out or a page couldn't be read
    unsigned readFailures = 0;
};
// The objects of `types` (typeRecord addresses, 0 ignored) in the script heaps. The VM moves objects when it
// allocates: an address found here is good until the next script call or WAIT.
HeapScan findObjects(uintptr_t image, std::initializer_list<uintptr_t> types);

// True when this is the build these offsets were read from and its script-call entry is the expected code.
bool supported(uintptr_t image);

struct FunctionRef { uint32_t offset, padding; uintptr_t program; };
// Calls `function` on the story script's thread. False when it faulted or didn't return: the VM's state is then
// unknown, uncertain() turns true and every later call is refused until the game restarts. `who` names the feature
// in the log line.
bool call(uintptr_t image, Context context, FunctionRef* function, uint32_t count, const uint64_t* arguments,
          uint32_t returns, uint64_t* result, const char* who);
bool uncertain();
}  // namespace storyVm
#endif
