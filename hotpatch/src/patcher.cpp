#include "hotswap/patcher.hpp"

#include "hotswap/jump.hpp"
#include "hotswap/log.hpp"
#include "hotswap/platform.hpp"
#include "hotswap/symbols.hpp"

namespace hotswap {

void Patcher::record_originals(const std::vector<std::string> &symbols) {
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
}

bool Patcher::redirect(const std::vector<std::pair<std::string, uint8_t *>> &new_entries, Result &result,
                       std::string &error) {
    result = {};
    std::vector<platform::CodeWrite> writes;
    std::vector<std::pair<std::string, uint8_t *>> fresh;
    for (const auto &[sym, now] : new_entries) {
        auto it = functions_.find(sym);
        if (!now || it == functions_.end())
            continue;
        if (it->second.unpatchable) {
            ++result.skipped;
            continue;
        }
        for (size_t i = 0; i < it->second.entries.size(); ++i) {
            if (it->second.entries[i] == now)
                continue; // never jump from a function to itself
            platform::CodeWrite w;
            w.addr = it->second.entries[i] + it->second.room_offsets[i];
            w.size = encode_jump(w.bytes, reinterpret_cast<uintptr_t>(w.addr), reinterpret_cast<uintptr_t>(now));
            writes.push_back(w);
        }
        fresh.emplace_back(sym, now);
    }

    if (!platform::apply_writes(writes, error))
        return false;

    // The new versions become "previous" ones for the next patch.
    for (auto &[sym, entry] : fresh) {
        long room = find_patch_room(entry);
        if (room >= 0) {
            functions_[sym].entries.push_back(entry);
            functions_[sym].room_offsets.push_back(room);
        }
    }
    result.functions = fresh.size();
    result.jumps = writes.size();
    return true;
}

} // namespace hotswap
