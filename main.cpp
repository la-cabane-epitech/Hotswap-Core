#include <dlfcn.h>
#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

namespace fs = std::filesystem;
using UpdateFn = void (*)();

UpdateFn load(int version) {
    // dlopen garde en cache un chemin déjà ouvert, donc on copie sous un nom unique
    std::string copy = "/tmp/plugin_" + std::to_string(version) + ".dylib";
    fs::copy_file("./libplugin.dylib", copy, fs::copy_options::overwrite_existing);

    void* lib = dlopen(copy.c_str(), RTLD_NOW);
    if (!lib) {
        std::printf("%s\n", dlerror());
        return nullptr;
    }
    return (UpdateFn)dlsym(lib, "update");
}

int main() {
    int version = 1;
    UpdateFn update = load(version);
    auto lastWrite = fs::last_write_time("./libplugin.dylib");

    while (true) {
        auto now = fs::last_write_time("./libplugin.dylib");
        if (now != lastWrite) {                 // le fichier a changé ?
            lastWrite = now;
            if (auto f = load(++version)) update = f;   // ← LE PATCH : on change l'adresse
        }
        update();                               // on saute à l'adresse actuelle
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
}