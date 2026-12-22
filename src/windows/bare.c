// What MinGW's runtime does at the start, for builds with Wine's development files only.
#include <windows.h>

BOOL WINAPI DllMainCRTStartup(HINSTANCE self, DWORD why, void *unused) { (void)self; (void)why; (void)unused; return TRUE; }
#ifdef BARE_PROGRAM
#include <stdlib.h>
int main(int, char **);
int __cdecl _configure_narrow_argv(int);
int __cdecl _initialize_narrow_environment(void);
void mainCRTStartup(void)
{
    _configure_narrow_argv(1);
    _initialize_narrow_environment();
    exit(main(*__p___argc(), *__p___argv()));
}
#endif

// Touches each page of a large stack frame, whose size is in rax.
__asm__(".globl ___chkstk_ms\n___chkstk_ms:\n"
        "    push %rcx\n    push %rax\n    cmp $0x1000, %rax\n    lea 24(%rsp), %rcx\n    jb 2f\n"
        "1:  sub $0x1000, %rcx\n    orq $0, (%rcx)\n    sub $0x1000, %rax\n    cmp $0x1000, %rax\n    ja 1b\n"
        "2:  sub %rax, %rcx\n    orq $0, (%rcx)\n    pop %rax\n    pop %rcx\n    ret\n");
