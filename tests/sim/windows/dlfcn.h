// compat.cpp: LoadLibrary and GetProcAddress.
#pragma once
#define RTLD_NOW 2
#define RTLD_LOCAL 0
void* dlopen(const char* path, int flags);
void* dlsym(void* lib, const char* name);
const char* dlerror();
int dlclose(void* lib);
