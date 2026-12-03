// Implémentation Linux (x86-64 et ARM64).
//
// Pause des threads : Linux n'a pas d'équivalent à thread_suspend. On envoie un
// signal à chaque autre thread (tgkill) ; son gestionnaire note le PC du thread
// puis attend qu'on le libère. Écriture : mprotect en RWX le temps d'écrire,
// puis retour en R-X.
#if defined(__linux__)

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "hotswap/platform.hpp"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <link.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <thread>
#include <ucontext.h>
#include <unistd.h>

namespace hotswap::platform {
namespace {

constexpr int kMaxThreads = 4096;

int g_signal = 0;
std::atomic<bool> g_hold{false};
std::atomic<int> g_parked{0};
std::atomic<int> g_released{0};
pid_t g_tids[kMaxThreads];
std::atomic<uintptr_t> g_pcs[kMaxThreads];
std::atomic<int> g_count{0};

pid_t current_tid() { return static_cast<pid_t>(syscall(SYS_gettid)); }

uintptr_t context_pc(void *uc_void) {
    auto *uc = static_cast<ucontext_t *>(uc_void);
#if defined(__x86_64__)
    return static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RIP]);
#else
    return static_cast<uintptr_t>(uc->uc_mcontext.pc);
#endif
}

void on_suspend_signal(int, siginfo_t *, void *uc) {
    int saved_errno = errno;
    pid_t me = current_tid();
    int n = g_count.load();
    for (int i = 0; i < n; ++i) {
        if (g_tids[i] == me) {
            g_pcs[i].store(context_pc(uc));
            break;
        }
    }
    g_parked.fetch_add(1);
    while (g_hold.load())
        sched_yield();
    g_released.fetch_add(1);
    errno = saved_errno;
}

bool write_one(const CodeWrite &w, std::string &error) {
    const uintptr_t page = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
    auto addr = reinterpret_cast<uintptr_t>(w.addr);
    uintptr_t first = addr & ~(page - 1);
    size_t len = ((addr + w.size - 1) & ~(page - 1)) - first + page;
    auto *p = reinterpret_cast<void *>(first);

    if (mprotect(p, len, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        error = std::string("mprotect RWX refusé : ") + std::strerror(errno);
        return false;
    }
    std::memcpy(w.addr, w.bytes, w.size);
    __builtin___clear_cache(reinterpret_cast<char *>(w.addr), reinterpret_cast<char *>(w.addr) + w.size);
    if (mprotect(p, len, PROT_READ | PROT_EXEC) != 0) {
        error = std::string("mprotect R-X refusé : ") + std::strerror(errno);
        return false;
    }
    return true;
}

bool pc_in_writes(uintptr_t pc, const std::vector<CodeWrite> &writes) {
    for (const auto &w : writes) {
        auto begin = reinterpret_cast<uintptr_t>(w.addr);
        if (pc > begin && pc < begin + w.size)
            return true;
    }
    return false;
}

// Liste les autres threads du processus. Appelé avant toute pause : peut allouer.
int list_other_threads() {
    pid_t me = current_tid();
    int n = 0;
    DIR *dir = opendir("/proc/self/task");
    if (!dir)
        return -1;
    while (dirent *e = readdir(dir)) {
        if (e->d_name[0] == '.')
            continue;
        pid_t tid = static_cast<pid_t>(std::atoi(e->d_name));
        if (tid != me && n < kMaxThreads)
            g_tids[n++] = tid;
    }
    closedir(dir);
    return n;
}

bool wait_for(const std::atomic<int> &counter, int expected) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (counter.load() < expected) {
        if (std::chrono::steady_clock::now() > deadline)
            return false;
        sched_yield();
    }
    return true;
}

} // namespace

void init() {
    g_signal = SIGRTMIN + 3;
    struct sigaction sa;
    std::memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_suspend_signal;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigfillset(&sa.sa_mask);
    sigaction(g_signal, &sa, nullptr);
}

void *find_original(const char *name) { return dlsym(RTLD_DEFAULT, name); }

bool apply_writes(const std::vector<CodeWrite> &writes, std::string &error) {
    for (int attempt = 0; attempt < 200; ++attempt) {
        int n = list_other_threads();
        if (n < 0) {
            error = "impossible de lire /proc/self/task";
            return false;
        }
        g_count.store(n);
        for (int i = 0; i < n; ++i)
            g_pcs[i].store(0);
        g_parked.store(0);
        g_released.store(0);
        g_hold.store(true);

        int sent = 0;
        for (int i = 0; i < n; ++i)
            if (syscall(SYS_tgkill, getpid(), g_tids[i], g_signal) == 0)
                ++sent; // ESRCH : le thread vient de se terminer

        if (!wait_for(g_parked, sent)) {
            g_hold.store(false);
            wait_for(g_released, g_parked.load());
            error = "un thread n'a pas répondu au signal de pause (signal bloqué ?)";
            return false;
        }

        bool busy = false;
        for (int i = 0; i < n && !busy; ++i)
            busy = pc_in_writes(g_pcs[i].load(), writes);

        bool ok = true;
        if (!busy)
            for (const auto &w : writes)
                if (!(ok = write_one(w, error)))
                    break;

        g_hold.store(false);
        wait_for(g_released, sent);
        if (!busy)
            return ok;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    error = "un thread est resté au milieu d'une entrée de fonction à patcher";
    return false;
}

const char *preload_env_var() { return "LD_PRELOAD"; }
const char *shared_lib_suffix() { return ".so"; }
std::vector<std::string> shared_link_flags() { return {"-shared"}; }
std::string symbol_to_dlsym_name(const std::string &nm_name) { return nm_name; }

} // namespace hotswap::platform

#endif // __linux__
