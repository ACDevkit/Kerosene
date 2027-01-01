// The script fibers' switches (compat.cpp: Windows fibers), only what the simulator uses.
#pragma once
#include <cstddef>
struct compat_stack_t { void* ss_sp; size_t ss_size; int ss_flags; };
struct ucontext_t { void* fiber = nullptr; void (*fn)() = nullptr; compat_stack_t uc_stack{}; ucontext_t* uc_link = nullptr; };
int getcontext(ucontext_t* c);
void makecontext(ucontext_t* c, void (*fn)(), int argc, ...);
int swapcontext(ucontext_t* from, const ucontext_t* to);
