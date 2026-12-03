// Agent de patch à chaud, chargé dans le processus cible.
//
// Boucle : surveiller les sources de compile_commands.json → recompiler la TU
// modifiée avec ses flags d'origine → la linker en bibliothèque partagée →
// dlopen → pour chaque fonction exportée, écrire un saut à l'entrée de toutes
// ses anciennes versions (exécutable + patchs précédents) vers la nouvelle.
#include "hotswap/hotswap.h"

#include "hotswap/compile_db.hpp"
#include "hotswap/jump.hpp"
#include "hotswap/platform.hpp"
#include "hotswap/process.hpp"

#include <atomic>
#include <chrono>
#include <cxxabi.h>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <filesystem>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace hotswap {
namespace {

bool g_verbose = false;

// Une seule écriture par ligne, pour ne pas s'entremêler avec la sortie du programme.
template <typename... Args> void log(const char *fmt, Args... args) {
    char body[8192];
    std::snprintf(body, sizeof body, fmt, args...);
    std::string line = std::string("[hotswap] ") + body + "\n";
    ssize_t ignored = write(STDERR_FILENO, line.data(), line.size());
    (void)ignored;
}

double ms_since(Clock::time_point t) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

struct WatchedFile {
    CompileCommand command;
    fs::file_time_type mtime;
};

/// Toutes les adresses connues d'une fonction : l'originale puis chaque patch.
struct FunctionVersions {
    std::vector<uint8_t *> entries;
    std::vector<long> room_offsets; ///< Décalage de la zone de NOP pour chaque entrée.
    bool unpatchable = false;       ///< L'originale n'a pas de zone réservée : on n'y touche pas.
};

class Agent {
public:
    explicit Agent(std::vector<CompileCommand> db) {
        for (auto &cc : db) {
            std::error_code ec;
            auto t = fs::last_write_time(cc.file, ec);
            if (!ec)
                files_.push_back({std::move(cc), t});
        }
        work_dir_ = fs::temp_directory_path() / ("hotswap-" + std::to_string(getpid()));
        fs::create_directories(work_dir_);
    }

    size_t file_count() const { return files_.size(); }

    [[noreturn]] void run() {
        while (true) {
            for (auto &f : files_) {
                std::error_code ec;
                auto t = fs::last_write_time(f.command.file, ec);
                if (ec || t == f.mtime)
                    continue;
                // Laisse l'éditeur finir d'écrire le fichier.
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
                f.mtime = fs::last_write_time(f.command.file, ec);
                reload(f.command);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

private:
    std::vector<WatchedFile> files_;
    std::map<std::string, FunctionVersions> functions_;
    fs::path work_dir_;
    int generation_ = 0; ///< Numérote les fichiers temporaires, échecs compris.
    int applied_ = 0;    ///< Numéro de version affiché : patchs réellement appliqués.

    // Même commande que le build normal, avec une sortie à nous, sans depfile, et en -fPIC.
    std::vector<std::string> patch_compile_args(const CompileCommand &cc, const std::string &obj) const {
        std::vector<std::string> out;
        const auto &a = cc.arguments;
        for (size_t i = 0; i < a.size(); ++i) {
            const std::string &arg = a[i];
            if (arg == "-o" || arg == "-MF" || arg == "-MT" || arg == "-MQ") {
                ++i; // on saute aussi la valeur
                continue;
            }
            if (arg == "-MD" || arg == "-MMD")
                continue;
            out.push_back(arg);
        }
        out.push_back("-fPIC");
        out.push_back("-o");
        out.push_back(obj);
        return out;
    }

    // Le driver (cc, c++, clang…) sert aussi au link ; on garde un éventuel ccache devant.
    static std::vector<std::string> compiler_driver(const CompileCommand &cc) {
        std::vector<std::string> out{cc.arguments[0]};
        std::string base = fs::path(cc.arguments[0]).filename().string();
        if ((base == "ccache" || base == "sccache") && cc.arguments.size() > 1)
            out.push_back(cc.arguments[1]);
        return out;
    }

    struct ObjectSymbols {
        std::vector<std::string> functions;   ///< Fonctions globales non weak (type T) : à rediriger.
        std::vector<std::string> fresh_state; ///< Variables dont le patch a sa propre copie neuve.
    };

    static std::string demangle(const std::string &name) {
        int status = 0;
        char *out = abi::__cxa_demangle(name.c_str(), nullptr, nullptr, &status);
        std::string s = (status == 0 && out) ? out : name;
        std::free(out);
        return s;
    }

    // Ce qui n'est pas de l'état utilisateur : variables de garde, vtables, typeinfo, symboles internes.
    static bool is_bookkeeping(const std::string &name) {
        for (const char *prefix : {"_ZGV", "_ZTV", "_ZTI", "_ZTS", "_ZTT", "__"})
            if (name.rfind(prefix, 0) == 0)
                return true;
        return name.find("__func__") != std::string::npos || name.find('.') != std::string::npos ||
               name.find('$') != std::string::npos; // ex. $tlv$init (thread_local sous macOS)
    }

    static ObjectSymbols scan_object(const std::string &obj, std::string &error) {
        ObjectSymbols out;
        // Les symboles weak (fonctions inline, templates, statiques d'en-têtes) sont
        // fusionnés avec ceux du programme au chargement : le patch ne les utilise
        // jamais, inutile de les rediriger ou de les signaler. Sous Linux, nm leur
        // donne les types W/V/u, filtrés plus bas ; sous macOS il faut --no-weak.
#if defined(__APPLE__)
        RunResult r = run_command({"nm", "--no-weak", obj}, "");
#else
        RunResult r = run_command({"nm", obj}, "");
#endif
        if (r.exit_code != 0) {
            error = "nm a échoué : " + r.output;
            return out;
        }
        std::istringstream lines(r.output);
        std::string line;
        while (std::getline(lines, line)) {
            std::istringstream fields(line);
            std::string addr, type, raw;
            if (!(fields >> addr >> type >> raw) || type.size() != 1)
                continue;
#if defined(__APPLE__)
            if (raw.empty() || raw[0] != '_')
                continue; // ltmp*, GCC_except_table*… : symboles internes du compilateur
#endif
            const std::string name = platform::symbol_to_dlsym_name(raw);
            const char t = type[0];
            if (t == 'T') {
                out.functions.push_back(name);
            } else if (t == 'b' || t == 'd' || t == 's' ||
                       (!platform::kGlobalsInterposed && (t == 'B' || t == 'D' || t == 'S'))) {
                if (!is_bookkeeping(name))
                    out.fresh_state.push_back(demangle(name));
            }
        }
        return out;
    }

    void reload(const CompileCommand &cc) {
        const auto t0 = Clock::now();
        const std::string name = fs::path(cc.file).filename().string();
        const int gen = ++generation_;
        const std::string stem = fs::path(cc.file).stem().string() + "_" + std::to_string(gen);
        const std::string obj = (work_dir_ / (stem + ".o")).string();
        const std::string lib = (work_dir_ / ("lib" + stem + platform::shared_lib_suffix())).string();

        // 1. Recompilation de la TU modifiée.
        RunResult r = run_command(patch_compile_args(cc, obj), cc.directory);
        if (r.exit_code != 0) {
            log("%s : erreur de compilation, le programme garde l'ancien code.\n%s", name.c_str(),
                r.output.c_str());
            return;
        }
        const double compile_ms = ms_since(t0);

        // 2. Link en bibliothèque partagée ; les symboles des autres TU restent
        //    non résolus et seront trouvés dans l'exécutable au dlopen.
        const auto t1 = Clock::now();
        std::vector<std::string> link = compiler_driver(cc);
        for (auto &f : platform::shared_link_flags())
            link.push_back(f);
        link.insert(link.end(), {"-o", lib, obj});
        r = run_command(link, cc.directory);
        if (r.exit_code != 0) {
            log("%s : échec du link du patch.\n%s", name.c_str(), r.output.c_str());
            return;
        }
        const double link_ms = ms_since(t1);

        // 3. Chargement.
        const auto t2 = Clock::now();
        std::string error;
        ObjectSymbols scanned = scan_object(obj, error);
        const std::vector<std::string> &symbols = scanned.functions;
        if (!error.empty()) {
            log("%s : %s", name.c_str(), error.c_str());
            return;
        }
        // Adresses d'origine cherchées avant de charger le patch : ainsi la
        // recherche ne peut jamais tomber sur la nouvelle version.
        for (const std::string &sym : symbols) {
            if (functions_.count(sym))
                continue;
            FunctionVersions v;
            if (auto *orig = static_cast<uint8_t *>(platform::find_original(sym.c_str()))) {
                long room = find_patch_room(orig);
                if (room < 0) {
                    v.unpatchable = true;
                    if (g_verbose)
                        log("%s ignorée : pas de zone réservée (-fpatchable-function-entry manquant ?)",
                            demangle(sym).c_str());
                } else {
                    v.entries.push_back(orig);
                    v.room_offsets.push_back(room);
                }
            }
            functions_.emplace(sym, std::move(v));
        }

        void *handle = dlopen(lib.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (!handle) {
            log("%s : dlopen a échoué : %s", name.c_str(), dlerror());
            return;
        }
        const double load_ms = ms_since(t2);

        // 4. Préparation des sauts : toutes les anciennes versions → la nouvelle.
        const auto t3 = Clock::now();
        std::vector<platform::CodeWrite> writes;
        std::vector<std::pair<std::string, uint8_t *>> fresh;
        int skipped = 0;
        for (const std::string &sym : symbols) {
            auto *now = static_cast<uint8_t *>(dlsym(handle, sym.c_str()));
            auto it = functions_.find(sym);
            if (!now || it == functions_.end())
                continue;
            if (it->second.unpatchable) {
                ++skipped;
                continue;
            }

            for (size_t i = 0; i < it->second.entries.size(); ++i) {
                if (it->second.entries[i] == now)
                    continue; // jamais de saut d'une fonction vers elle-même
                platform::CodeWrite w;
                w.addr = it->second.entries[i] + it->second.room_offsets[i];
                w.size = encode_jump(w.bytes, reinterpret_cast<uintptr_t>(w.addr),
                                     reinterpret_cast<uintptr_t>(now));
                writes.push_back(w);
            }
            fresh.emplace_back(sym, now);
        }

        if (!platform::apply_writes(writes, error)) {
            log("%s : patch annulé : %s", name.c_str(), error.c_str());
            return;
        }
        const double patch_ms = ms_since(t3);

        // Les nouvelles versions deviennent des « anciennes » pour le prochain patch.
        for (auto &[sym, entry] : fresh) {
            long room = find_patch_room(entry);
            if (room >= 0) {
                functions_[sym].entries.push_back(entry);
                functions_[sym].room_offsets.push_back(room);
            }
        }

        log("%s rechargé (v%d) : %zu fonction(s), %zu saut(s)%s | compile %.0f ms, link %.0f ms, "
            "chargement %.1f ms, patch %.2f ms, total %.0f ms",
            name.c_str(), ++applied_, fresh.size(), writes.size(),
            skipped ? " (certaines ignorées)" : "", compile_ms, link_ms, load_ms, patch_ms, ms_since(t0));

        if (!scanned.fresh_state.empty()) {
            std::string list;
            for (size_t i = 0; i < scanned.fresh_state.size() && i < 6; ++i)
                list += (i ? ", " : "") + scanned.fresh_state[i];
            if (scanned.fresh_state.size() > 6)
                list += ", … (" + std::to_string(scanned.fresh_state.size()) + " au total)";
            log("%s : ATTENTION, ces variables repartent de leur valeur initiale dans le nouveau code : %s",
                name.c_str(), list.c_str());
        }
    }
};

std::atomic<bool> g_started{false};

// Le compilateur lancé par l'agent ne doit pas hériter de l'injection.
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
