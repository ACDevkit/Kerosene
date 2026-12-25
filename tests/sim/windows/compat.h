// What the simulator takes from POSIX, for a build of it on Windows: included before everything else (g++ in this
// folder). The real Windows calls are in compat.cpp, which never sees the simulator's stand-in windows.h.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <ctime>
#include <string>
#include <sys/types.h>
#include <sys/stat.h>
#include <io.h>
#include <direct.h>
int compat_mkdir(const char* path);
int compat_rename(const char* from, const char* to);  // replaces the target, as on Linux
int compat_stat(const char* path, struct stat* out);  // a slash at the end is fine, as on Linux
int setenv(const char* name, const char* value, int overwrite);
int unsetenv(const char* name);
inline struct tm* localtime_r(const time_t* t, struct tm* out) { return localtime_s(out, t) ? nullptr : out; }
inline struct tm* gmtime_r(const time_t* t, struct tm* out) { return gmtime_s(out, t) ? nullptr : out; }
#define stat(path, out) compat_stat(path, out)  // the call only: "struct stat x" stays the type
FILE* open_memstream(char** buf, size_t* len);  // a file in memory: compat_fclose hands its bytes over
int compat_fclose(FILE* f);
void* aligned_alloc(size_t align, size_t size);
