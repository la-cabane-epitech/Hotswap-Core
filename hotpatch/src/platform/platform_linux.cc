// Linux implementation (x86-64 and ARM64).
//
// Pausing threads: Linux has no thread_suspend equivalent. A signal is sent to
// every other thread (tgkill); its handler records the thread's PC, then waits
// until it is released. Writing: mprotect to RWX while writing, then back to
// R-X.
#if defined(__linux__)

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "hotswap/platform/platform.h"

#include <dirent.h>
#include <dlfcn.h>
#include <link.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <thread>

#include "hotswap/error.h"

namespace hotswap::platform {
namespace {

constexpr int kMaxThreads = 4096;

int suspend_signal = 0;
std::atomic<bool> hold_threads{false};
std::atomic<int> parked_count{0};
std::atomic<int> released_count{0};
pid_t thread_ids[kMaxThreads];
std::atomic<uintptr_t> thread_pcs[kMaxThreads];
std::atomic<int> thread_count{0};

pid_t CurrentTid() { return static_cast<pid_t>(syscall(SYS_gettid)); }

uintptr_t ContextPc(void* uc_void) {
  auto* uc = static_cast<ucontext_t*>(uc_void);
#if defined(__x86_64__)
  return static_cast<uintptr_t>(uc->uc_mcontext.gregs[REG_RIP]);
#else
  return static_cast<uintptr_t>(uc->uc_mcontext.pc);
#endif
}

void OnSuspendSignal(int, siginfo_t*, void* uc) {
  int saved_errno = errno;
  pid_t me = CurrentTid();
  int n = thread_count.load();
  for (int i = 0; i < n; ++i) {
    if (thread_ids[i] == me) {
      thread_pcs[i].store(ContextPc(uc));
      break;
    }
  }
  parked_count.fetch_add(1);
  while (hold_threads.load()) sched_yield();
  released_count.fetch_add(1);
  errno = saved_errno;
}

// Runs while the other threads are paused: no allocation, no exception.
// Returns nullptr on success, or the step that failed (errno is set).
const char* WriteOne(const CodeWrite& w) {
  const uintptr_t page = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
  auto addr = reinterpret_cast<uintptr_t>(w.addr);
  uintptr_t first = addr & ~(page - 1);
  size_t len = ((addr + w.size - 1) & ~(page - 1)) - first + page;
  auto* p = reinterpret_cast<void*>(first);

  if (mprotect(p, len, PROT_READ | PROT_WRITE | PROT_EXEC) != 0)
    return "mprotect RWX refusé";
  std::memcpy(w.addr, w.bytes, w.size);
  __builtin___clear_cache(reinterpret_cast<char*>(w.addr),
                          reinterpret_cast<char*>(w.addr) + w.size);
  if (mprotect(p, len, PROT_READ | PROT_EXEC) != 0)
    return "mprotect R-X refusé";
  return nullptr;
}

bool PcInWrites(uintptr_t pc, const std::vector<CodeWrite>& writes) {
  for (const auto& w : writes) {
    auto begin = reinterpret_cast<uintptr_t>(w.addr);
    if (pc > begin && pc < begin + w.size) return true;
  }
  return false;
}

// Lists the other threads of the process. Called before any pause: may
// allocate.
int ListOtherThreads() {
  pid_t me = CurrentTid();
  int n = 0;
  DIR* dir = opendir("/proc/self/task");
  if (!dir) return -1;
  while (dirent* e = readdir(dir)) {
    if (e->d_name[0] == '.') continue;
    pid_t tid = static_cast<pid_t>(std::atoi(e->d_name));
    if (tid != me && n < kMaxThreads) thread_ids[n++] = tid;
  }
  closedir(dir);
  return n;
}

bool WaitFor(const std::atomic<int>& counter, int expected) {
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (counter.load() < expected) {
    if (std::chrono::steady_clock::now() > deadline) return false;
    sched_yield();
  }
  return true;
}

}  // namespace

void Init() {
  suspend_signal = SIGRTMIN + 3;
  struct sigaction sa;
  std::memset(&sa, 0, sizeof(sa));
  sa.sa_sigaction = OnSuspendSignal;
  sa.sa_flags = SA_SIGINFO | SA_RESTART;
  sigfillset(&sa.sa_mask);
  sigaction(suspend_signal, &sa, nullptr);
}

void* FindOriginal(const char* name) { return dlsym(RTLD_DEFAULT, name); }

void ApplyWrites(const std::vector<CodeWrite>& writes) {
  for (int attempt = 0; attempt < 200; ++attempt) {
    int n = ListOtherThreads();
    if (n < 0) throw Error("impossible de lire /proc/self/task");
    thread_count.store(n);
    for (int i = 0; i < n; ++i) thread_pcs[i].store(0);
    parked_count.store(0);
    released_count.store(0);
    hold_threads.store(true);

    int sent = 0;
    for (int i = 0; i < n; ++i)
      if (syscall(SYS_tgkill, getpid(), thread_ids[i], suspend_signal) == 0)
        ++sent;  // ESRCH: the thread has just exited

    if (!WaitFor(parked_count, sent)) {
      hold_threads.store(false);
      WaitFor(released_count, parked_count.load());
      throw Error(
          "un thread n'a pas répondu au signal de pause (signal bloqué ?)");
    }

    bool busy = false;
    for (int i = 0; i < n && !busy; ++i)
      busy = PcInWrites(thread_pcs[i].load(), writes);

    const char* failed = nullptr;
    int failed_errno = 0;
    if (!busy) {
      for (const auto& w : writes) {
        if ((failed = WriteOne(w))) {
          failed_errno = errno;
          break;
        }
      }
    }

    hold_threads.store(false);
    WaitFor(released_count, sent);
    // The threads run again: from here on, throwing is safe.
    if (failed)
      throw Error(std::string(failed) + " : " + std::strerror(failed_errno));
    if (!busy) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  throw Error(
      "un thread est resté au milieu d'une entrée de fonction à patcher");
}

const char* PreloadEnvVar() { return "LD_PRELOAD"; }
const char* SharedLibSuffix() { return ".so"; }
std::vector<std::string> SharedLinkFlags() { return {"-shared"}; }
std::string SymbolToDlsymName(const std::string& nm_name) { return nm_name; }

}  // namespace hotswap::platform

#endif  // __linux__
