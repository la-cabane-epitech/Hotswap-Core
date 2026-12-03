// Hot patching agent, loaded into the target process.
//
// The Agent only orchestrates; each step is its own component:
//   FileWatcher → Compiler → Linker → read_symbols + Loader → Patcher
// It also measures how long each step takes and reports it.
#include "hotswap/hotswap.h"

#include "hotswap/compile_db.hpp"
#include "hotswap/compiler.hpp"
#include "hotswap/file_watcher.hpp"
#include "hotswap/linker.hpp"
#include "hotswap/loader.hpp"
#include "hotswap/log.hpp"
#include "hotswap/patcher.hpp"
#include "hotswap/platform.hpp"
#include "hotswap/symbols.hpp"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace hotswap {
namespace {

double ms_since(Clock::time_point t) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

class Agent {
public:
    explicit Agent(std::vector<CompileCommand> db) : watcher_(std::move(db)) {
        work_dir_ = fs::temp_directory_path() / ("hotswap-" + std::to_string(getpid()));
        fs::create_directories(work_dir_);
    }

    size_t file_count() const { return watcher_.size(); }

    [[noreturn]] void run() {
        while (true) {
            for (const CompileCommand &cc : watcher_.changed())
                reload(cc);
            std::this_thread::sleep_for(FileWatcher::kPollInterval);
        }
    }

private:
    FileWatcher watcher_;
    Compiler compiler_;
    Linker linker_;
    Loader loader_;
    Patcher patcher_;
    fs::path work_dir_;
    int generation_ = 0; ///< Numbers temporary files, failures included.
    int applied_ = 0;    ///< Displayed version number: patches actually applied.

    void reload(const CompileCommand &cc) {
        const auto t0 = Clock::now();
        const std::string name = fs::path(cc.file).filename().string();
        const std::string stem = fs::path(cc.file).stem().string() + "_" + std::to_string(++generation_);
        const std::string obj = (work_dir_ / (stem + ".o")).string();
        const std::string lib = (work_dir_ / ("lib" + stem + platform::shared_lib_suffix())).string();
        std::string error;

        // 1. Recompile the modified TU.
        if (!compiler_.compile(cc, obj, error)) {
            log("%s : erreur de compilation, le programme garde l'ancien code.\n%s", name.c_str(),
                error.c_str());
            return;
        }
        const double compile_ms = ms_since(t0);

        // 2. Link it as a shared library.
        const auto t1 = Clock::now();
        if (!linker_.link(cc, obj, lib, error)) {
            log("%s : échec du link du patch.\n%s", name.c_str(), error.c_str());
            return;
        }
        const double link_ms = ms_since(t1);

        // 3. Load it. The original addresses are recorded first, so the lookup
        //    can never land on the new version.
        const auto t2 = Clock::now();
        ObjectSymbols symbols = read_symbols(obj, error);
        if (!error.empty()) {
            log("%s : %s", name.c_str(), error.c_str());
            return;
        }
        patcher_.record_originals(symbols.functions);
        LoadedPatch patch = loader_.load(lib, error);
        if (!patch) {
            log("%s : %s", name.c_str(), error.c_str());
            return;
        }
        const double load_ms = ms_since(t2);

        // 4. Redirect every previous version to the new one.
        const auto t3 = Clock::now();
        std::vector<std::pair<std::string, uint8_t *>> entries;
        for (const std::string &sym : symbols.functions)
            entries.emplace_back(sym, patch.find(sym));
        Patcher::Result result;
        if (!patcher_.redirect(entries, result, error)) {
            log("%s : patch annulé : %s", name.c_str(), error.c_str());
            return;
        }
        const double patch_ms = ms_since(t3);

        log("%s rechargé (v%d) : %zu fonction(s), %zu saut(s)%s | compile %.0f ms, link %.0f ms, "
            "chargement %.1f ms, patch %.2f ms, total %.0f ms",
            name.c_str(), ++applied_, result.functions, result.jumps,
            result.skipped ? " (certaines ignorées)" : "", compile_ms, link_ms, load_ms, patch_ms,
            ms_since(t0));
        warn_fresh_state(name, symbols.fresh_state);
    }

    // Variables defined in the TU that the patch does not share with the program.
    static void warn_fresh_state(const std::string &name, const std::vector<std::string> &vars) {
        if (vars.empty())
            return;
        std::string list;
        for (size_t i = 0; i < vars.size() && i < 6; ++i)
            list += (i ? ", " : "") + vars[i];
        if (vars.size() > 6)
            list += ", … (" + std::to_string(vars.size()) + " au total)";
        log("%s : ATTENTION, ces variables repartent de leur valeur initiale dans le nouveau code : %s",
            name.c_str(), list.c_str());
    }
};

std::atomic<bool> g_started{false};

// The compiler started by the agent must not inherit the injection.
void restore_preload_env() {
    const char *var = platform::preload_env_var();
    if (const char *prev = std::getenv("HOTSWAP_PREV_PRELOAD")) {
        if (*prev)
            setenv(var, prev, 1);
        else
            unsetenv(var);
        unsetenv("HOTSWAP_PREV_PRELOAD");
    }
}

} // namespace
} // namespace hotswap

extern "C" int hotswap_start(const char *compile_db) {
    using namespace hotswap;
    if (g_started.exchange(true))
        return 0;
    g_verbose = std::getenv("HOTSWAP_VERBOSE") != nullptr;

    std::vector<CompileCommand> db;
    try {
        db = load_compile_db(compile_db);
    } catch (const std::exception &e) {
        log("%s", e.what());
        return -1;
    }

    platform::init();
    auto *agent = new Agent(std::move(db));
    if (agent->file_count() == 0) {
        log("aucun fichier source à surveiller dans %s", compile_db);
        return -1;
    }
    log("surveillance de %zu fichier(s) source", agent->file_count());
    std::thread([agent] { agent->run(); }).detach();
    return 0;
}

__attribute__((constructor)) static void hotswap_autostart() {
    hotswap::restore_preload_env();
    if (const char *db = std::getenv("HOTSWAP_COMPILE_DB"))
        hotswap_start(db);
}
