// Lanceur `hotswap` : démarre un programme avec l'agent injecté, sans modifier
// son code. Usage : hotswap [-p compile_commands.json] [-v] -- programme [args...]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
constexpr const char *kPreloadVar = "DYLD_INSERT_LIBRARIES";
constexpr const char *kAgentName = "libhotswap_agent.dylib";
#else
constexpr const char *kPreloadVar = "LD_PRELOAD";
constexpr const char *kAgentName = "libhotswap_agent.so";
#endif

namespace fs = std::filesystem;

namespace {

fs::path self_path() {
#if defined(__APPLE__)
    char buf[4096];
    uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) == 0)
        return fs::canonical(buf);
    return {};
#else
    return fs::read_symlink("/proc/self/exe");
#endif
}

int usage() {
    std::fprintf(stderr,
                 "usage : hotswap [-p compile_commands.json] [-v] [--] programme [args...]\n"
                 "  -p  base de compilation (défaut : cherchée à côté du programme en remontant,\n"
                 "      puis dans ./ et ./build/)\n"
                 "  -v  journal détaillé\n");
    return 2;
}

// CMake écrit compile_commands.json à la racine du dossier de build, et le binaire
// est dans ce dossier ou un sous-dossier : on remonte depuis le binaire.
std::string find_compile_db(const std::string &program) {
    if (program.find('/') != std::string::npos) {
        std::error_code ec;
        fs::path dir = fs::canonical(program, ec).parent_path();
        for (int depth = 0; !ec && depth < 4 && !dir.empty(); ++depth, dir = dir.parent_path()) {
            if (fs::exists(dir / "compile_commands.json"))
                return (dir / "compile_commands.json").string();
            if (dir == dir.root_path())
                break;
        }
    }
    for (const char *candidate : {"compile_commands.json", "build/compile_commands.json"})
        if (fs::exists(candidate))
            return candidate;
    return {};
}

} // namespace

int main(int argc, char **argv) {
    std::string db;
    bool verbose = false;
    int i = 1;
    for (; i < argc; ++i) {
        if (std::strcmp(argv[i], "--") == 0) {
            ++i;
            break;
        }
        if (argv[i][0] != '-')
            break; // premier argument qui n'est pas une option : c'est le programme
        if (std::strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            db = argv[++i];
        else if (std::strcmp(argv[i], "-v") == 0)
            verbose = true;
        else
            return usage();
    }
    if (i >= argc)
        return usage();

    if (db.empty())
        db = find_compile_db(argv[i]);
    if (db.empty() || !fs::exists(db)) {
        std::fprintf(stderr, "hotswap : compile_commands.json introuvable à côté du programme ni dans le "
                             "dossier courant (option -p, et CMAKE_EXPORT_COMPILE_COMMANDS=ON côté projet)\n");
        return 1;
    }
    if (verbose)
        std::fprintf(stderr, "hotswap : base de compilation %s\n", fs::absolute(db).c_str());

    fs::path agent = self_path().parent_path() / kAgentName;
    if (!fs::exists(agent)) {
        std::fprintf(stderr, "hotswap : agent introuvable : %s\n", agent.c_str());
        return 1;
    }

    const char *prev = std::getenv(kPreloadVar);
    std::string preload = agent.string();
    if (prev && *prev)
        preload += std::string(":") + prev;
    setenv("HOTSWAP_PREV_PRELOAD", prev ? prev : "", 1);
    setenv(kPreloadVar, preload.c_str(), 1);
    setenv("HOTSWAP_COMPILE_DB", fs::absolute(db).c_str(), 1);
    if (verbose)
        setenv("HOTSWAP_VERBOSE", "1", 1);

    execvp(argv[i], argv + i);
    std::perror("hotswap : impossible de lancer le programme");
    return 127;
}
