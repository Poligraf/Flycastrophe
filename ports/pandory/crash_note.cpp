// A crash writes what is needed to find it into the log (stderr): signal, address, registers, part of the stack, the memory map.
// PANDORY_NO_CRASH_NOTE=1 turns it off. Only write(2) is used after the signal.
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <initializer_list>
#include <ucontext.h>
#include <unistd.h>

namespace {
void text(const char* s) { if (write(2, s, std::strlen(s)) < 0) return; }
void hex(const char* name, uintptr_t v) {
    char b[2 + 2 * sizeof v + 1];
    int n = 0;
    b[n++] = '0'; b[n++] = 'x';
    for (int i = int(2 * sizeof v) - 1; i >= 0; --i) b[n++] = "0123456789abcdef"[(v >> (4 * i)) & 15];
    b[n] = 0;
    text(name); text(b);
}
void file(const char* path) {
    const int f = open(path, O_RDONLY);
    if (f < 0) return;
    char b[1024];
    for (ssize_t n; (n = read(f, b, sizeof b)) > 0;) if (write(2, b, size_t(n)) < 0) break;
    close(f);
}
void note(int sig, siginfo_t* info, void* context) {
    hex("\nCRASH: signal ", uintptr_t(sig));
    hex(" address ", uintptr_t(info->si_addr));
    text("\n");
    uintptr_t sp = 0;
#if defined(__arm__)
    const auto& r = static_cast<ucontext_t*>(context)->uc_mcontext;
    const unsigned long v[] = {r.arm_r0, r.arm_r1, r.arm_r2, r.arm_r3, r.arm_r4, r.arm_r5, r.arm_r6, r.arm_r7, r.arm_r8,
                               r.arm_r9, r.arm_r10, r.arm_fp, r.arm_ip, r.arm_sp, r.arm_lr, r.arm_pc};
    static const char* const names[] = {"r0 ", " r1 ", " r2 ", " r3 ", "\nr4 ", " r5 ", " r6 ", " r7 ", "\nr8 ", " r9 ", " r10 ",
                                        " fp ", "\nip ", " sp ", " lr ", " pc "};
    for (int i = 0; i < 16; ++i) hex(names[i], v[i]);
    text("\n");
    sp = r.arm_sp;
#else
    (void)context;
#endif
    if (sp) {   // stay on the stack pointer's own page
        const auto* w = reinterpret_cast<const uintptr_t*>(sp & ~uintptr_t(sizeof(uintptr_t) - 1));
        const auto* end = reinterpret_cast<const uintptr_t*>((sp | 4095) + 1);
        for (int i = 0; i < 64 && w < end; ++i, ++w) hex(i % 8 ? " " : "\nstack ", *w);
        text("\n");
    }
    file("/proc/self/maps");
    file("/proc/self/status");
    file("/proc/meminfo");
    raise(sig);
}
struct Install {
    Install() {
        if (std::getenv("PANDORY_NO_CRASH_NOTE")) return;
        static char alternate[65536];
        stack_t s{};
        s.ss_sp = alternate;
        s.ss_size = sizeof alternate;
        sigaltstack(&s, nullptr);
        struct sigaction a{};
        a.sa_sigaction = note;
        a.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
        for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(sig, &a, nullptr);
    }
} install;
}  // namespace
