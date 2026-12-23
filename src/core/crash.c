// See crash.h. Handlers run while everything may be broken: no memory, no locks, no printf.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE // for the registers
#endif
#include <signal.h>
#include <stdint.h>
#include <string.h>
#include "core/crash.h"
#include "core/log.h"

static uintptr_t start, size; // of this library in memory

static char *append(char *to, const char *text)
{
    while (*text) *to++ = *text++;
    return to;
}

static char *append_hex(char *to, uintptr_t value)
{
    int digits = 1;
    while (digits < 16 && value >> digits * 4) digits++;
    to = append(to, "0x");
    while (digits--) *to++ = "0123456789abcdef"[value >> digits * 4 & 15];
    return to;
}

// Only what happens in this library: the game's own runtime makes use of such errors all the time.
// The place is what `addr2line -f -e <library>` takes with its ImageBase added on Windows.
static void report(unsigned code, uintptr_t at, uintptr_t touched)
{
    static int told;
    char line[200], *to = line;
    if (at < start || at - start >= size || __atomic_exchange_n(&told, 1, __ATOMIC_RELAXED)) return;
    to = append(to, PROBLEM "the mod crashed at ");
    to = append_hex(to, at - start);
    to = append(to, " of its library, code ");
    to = append_hex(to, code);
    to = append(to, ", touching ");
    to = append_hex(to, touched);
    to = append(to, "\n");
    log_last_words(line, (size_t)(to - line));
}

#ifdef _WIN32

static LONG CALLBACK caught(EXCEPTION_POINTERS *what)
{
    const EXCEPTION_RECORD *error = what->ExceptionRecord;
    if (error->ExceptionCode >> 30 == 3 && !(error->ExceptionCode >> 29 & 1)) // an error, and of the system itself
        report(error->ExceptionCode, (uintptr_t)error->ExceptionAddress, error->NumberParameters > 1 ? error->ExceptionInformation[1] : 0);
    return EXCEPTION_CONTINUE_SEARCH;
}

void crash_watch(void)
{
    HMODULE self;
    if (start || !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void *)crash_watch, &self)) return;
    const char *base = (const char *)self;
    const IMAGE_NT_HEADERS *head = (const IMAGE_NT_HEADERS *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
    start = (uintptr_t)self;
    size = head->OptionalHeader.SizeOfImage;
    AddVectoredExceptionHandler(0, caught);
}

#else

#ifdef __APPLE__
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
#include <sys/ucontext.h>
extern const struct mach_header_64 __dso_handle;
#else
#include <ucontext.h>
extern const char __ehdr_start[] __attribute__((visibility("hidden"))), etext[] __attribute__((visibility("hidden")));
#endif

static const int SIGNALS[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL};
enum { COUNT = sizeof SIGNALS / sizeof *SIGNALS };
static struct sigaction before[COUNT];

static uintptr_t place_of(const void *context)
{
#if defined(__APPLE__) && defined(__aarch64__)
    return (uintptr_t)__darwin_arm_thread_state64_get_pc(((const ucontext_t *)context)->uc_mcontext->__ss);
#elif defined(__x86_64__) && !defined(__APPLE__)
    return (uintptr_t)((const ucontext_t *)context)->uc_mcontext.gregs[REG_RIP];
#else
    (void)context;
    return 0;
#endif
}

static void caught(int number, siginfo_t *info, void *context)
{
    int i = 0;
    while (i < COUNT - 1 && SIGNALS[i] != number) i++;
    const struct sigaction *next = &before[i];
    report((unsigned)number, place_of(context), (uintptr_t)info->si_addr);
    if (next->sa_flags & SA_SIGINFO) next->sa_sigaction(number, info, context);
    else if (next->sa_handler != SIG_DFL && next->sa_handler != SIG_IGN) next->sa_handler(number);
    else sigaction(number, next, NULL); // the same instruction fails again, and this time the system sees it
}

void crash_watch(void)
{
    if (start) return;
#ifdef __APPLE__
    unsigned long length = 0;
    start = (uintptr_t)getsegmentdata(&__dso_handle, "__TEXT", &length);
    size = length;
#else
    start = (uintptr_t)__ehdr_start;
    size = (uintptr_t)etext - start;
#endif
    for (int i = 0; i < COUNT; i++) {
        struct sigaction ours;
        if (sigaction(SIGNALS[i], NULL, &before[i])) continue;
        // As before in all but the function: .NET wants its own stack, and signals of its choice held back.
        ours = before[i];
        ours.sa_flags = (before[i].sa_flags & ~SA_RESETHAND) | SA_SIGINFO | SA_ONSTACK;
        ours.sa_sigaction = caught;
        sigaction(SIGNALS[i], &ours, NULL);
    }
}

#endif
