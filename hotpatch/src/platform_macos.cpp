// macOS implementation (ARM64 and x86-64).
//
// The executable's code pages cannot simply be made writable: removing the
// execute permission would crash the threads running that page, and macOS
// refuses RWX outside MAP_JIT. So we build a copy of the page, write the jump
// into it, make it R-X, then remap it atomically over the original
// (mach_vm_remap + VM_FLAGS_OVERWRITE).
//
// Limitation: does not work on binaries signed with the hardened runtime, nor
// on binaries protected by SIP (DYLD_INSERT_LIBRARIES is ignored there).
#if defined(__APPLE__)

#include "hotswap/platform.hpp"

#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <libkern/OSCacheControl.h>
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <thread>

namespace hotswap::platform {
namespace {

uintptr_t thread_pc(thread_t t) {
#if defined(__aarch64__) || defined(__arm64__)
    arm_thread_state64_t st;
    mach_msg_type_number_t count = ARM_THREAD_STATE64_COUNT;
    if (thread_get_state(t, ARM_THREAD_STATE64, reinterpret_cast<thread_state_t>(&st), &count) != KERN_SUCCESS)
        return 0;
    return static_cast<uintptr_t>(arm_thread_state64_get_pc(st));
#else
    x86_thread_state64_t st;
    mach_msg_type_number_t count = x86_THREAD_STATE64_COUNT;
    if (thread_get_state(t, x86_THREAD_STATE64, reinterpret_cast<thread_state_t>(&st), &count) != KERN_SUCCESS)
        return 0;
    return static_cast<uintptr_t>(st.__rip);
#endif
}

bool pc_in_writes(uintptr_t pc, const std::vector<CodeWrite> &writes) {
    for (const auto &w : writes) {
        auto begin = reinterpret_cast<uintptr_t>(w.addr);
        if (pc > begin && pc < begin + w.size)
            return true;
    }
    return false;
}

kern_return_t write_one(const CodeWrite &w) {
    const mach_vm_size_t page = vm_page_size;
    auto addr = reinterpret_cast<mach_vm_address_t>(w.addr);
    mach_vm_address_t first = addr & ~(page - 1);
    mach_vm_address_t last = (addr + w.size - 1) & ~(page - 1);
    mach_vm_size_t len = last - first + page;

    mach_vm_address_t scratch = 0;
    kern_return_t kr = mach_vm_allocate(mach_task_self(), &scratch, len, VM_FLAGS_ANYWHERE);
    if (kr != KERN_SUCCESS)
        return kr;
    std::memcpy(reinterpret_cast<void *>(scratch), reinterpret_cast<void *>(first), len);
    std::memcpy(reinterpret_cast<uint8_t *>(scratch) + (addr - first), w.bytes, w.size);
    kr = mach_vm_protect(mach_task_self(), scratch, len, FALSE, VM_PROT_READ | VM_PROT_EXECUTE);
    if (kr == KERN_SUCCESS) {
        vm_prot_t cur = 0, max = 0;
        mach_vm_address_t target = first;
        kr = mach_vm_remap(mach_task_self(), &target, len, 0, VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE,
                           mach_task_self(), scratch, FALSE, &cur, &max, VM_INHERIT_COPY);
    }
    mach_vm_deallocate(mach_task_self(), scratch, len);
    if (kr == KERN_SUCCESS)
        sys_icache_invalidate(w.addr, w.size);
    return kr;
}

} // namespace

void init() {}

void *find_original(const char *name) { return dlsym(RTLD_DEFAULT, name); }

bool apply_writes(const std::vector<CodeWrite> &writes, std::string &error) {
    thread_t self = mach_thread_self();
    bool done = false;

    for (int attempt = 0; attempt < 200 && !done; ++attempt) {
        thread_act_array_t threads = nullptr;
        mach_msg_type_number_t count = 0;
        if (task_threads(mach_task_self(), &threads, &count) != KERN_SUCCESS) {
            error = "task_threads a échoué";
            break;
        }
        for (mach_msg_type_number_t i = 0; i < count; ++i)
            if (threads[i] != self)
                thread_suspend(threads[i]);

        bool busy = false;
        for (mach_msg_type_number_t i = 0; i < count && !busy; ++i)
            if (threads[i] != self && pc_in_writes(thread_pc(threads[i]), writes))
                busy = true;

        if (!busy) {
            done = true;
            for (const auto &w : writes) {
                kern_return_t kr = write_one(w);
                if (kr != KERN_SUCCESS) {
                    error = std::string("écriture du code refusée : ") + mach_error_string(kr);
                    done = false;
                    break;
                }
            }
        }

        for (mach_msg_type_number_t i = 0; i < count; ++i) {
            if (threads[i] != self)
                thread_resume(threads[i]);
            mach_port_deallocate(mach_task_self(), threads[i]);
        }
        vm_deallocate(mach_task_self(), reinterpret_cast<vm_address_t>(threads), count * sizeof(thread_t));

        if (busy)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        else
            break; // success, or a write failure that retrying will not fix
    }
    mach_port_deallocate(mach_task_self(), self);
    if (!done && error.empty())
        error = "un thread est resté au milieu d'une entrée de fonction à patcher";
    return done;
}

const char *preload_env_var() { return "DYLD_INSERT_LIBRARIES"; }
const char *shared_lib_suffix() { return ".dylib"; }
std::vector<std::string> shared_link_flags() { return {"-dynamiclib", "-undefined", "dynamic_lookup"}; }

std::string symbol_to_dlsym_name(const std::string &nm_name) {
    return (!nm_name.empty() && nm_name[0] == '_') ? nm_name.substr(1) : nm_name;
}

} // namespace hotswap::platform

#endif // __APPLE__
