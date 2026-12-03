#include "hotswap/jump.hpp"

#include <cstring>

namespace hotswap {

#if defined(__x86_64__)

size_t encode_jump(uint8_t *out, uintptr_t from, uintptr_t to) {
    int64_t rel = static_cast<int64_t>(to) - static_cast<int64_t>(from + 5);
    if (rel >= INT32_MIN && rel <= INT32_MAX) {
        out[0] = 0xE9; // jmp rel32
        int32_t r = static_cast<int32_t>(rel);
        std::memcpy(out + 1, &r, 4);
        return 5;
    }
    // jmp qword ptr [rip+0] ; .quad target
    const uint8_t prefix[6] = {0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
    std::memcpy(out, prefix, 6);
    uint64_t target = to;
    std::memcpy(out + 6, &target, 8);
    return 14;
}

namespace {
// Length of an x86 NOP (0x90, 66 90, 0F 1F /0 and its 66 / 2E prefixes), 0 otherwise.
size_t nop_length(const uint8_t *p) {
    size_t n = 0;
    while (p[n] == 0x66 || p[n] == 0x2E)
        ++n;
    if (n > 8)
        return 0;
    if (p[n] == 0x90)
        return n + 1;
    if (p[n] != 0x0F || p[n + 1] != 0x1F)
        return 0;
    uint8_t modrm = p[n + 2];
    size_t len = n + 3;
    unsigned mod = modrm >> 6, rm = modrm & 7;
    if (mod != 3 && rm == 4)
        len += 1; // SIB
    if (mod == 1)
        len += 1;
    else if (mod == 2 || (mod == 0 && rm == 5))
        len += 4;
    return len;
}
} // namespace

long find_patch_room(const uint8_t *entry) {
    long start = 0;
    static const uint8_t endbr64[4] = {0xF3, 0x0F, 0x1E, 0xFA};
    if (std::memcmp(entry, endbr64, 4) == 0)
        start = 4;
    size_t room = 0;
    while (room < kPatchRoom) {
        size_t n = nop_length(entry + start + room);
        if (n == 0)
            break;
        room += n;
    }
    return room >= 14 ? start : -1;
}

#elif defined(__aarch64__) || defined(__arm64__)

size_t encode_jump(uint8_t *out, uintptr_t from, uintptr_t to) {
    int64_t rel = static_cast<int64_t>(to) - static_cast<int64_t>(from);
    if (rel >= -(1LL << 27) && rel < (1LL << 27)) {
        uint32_t b = 0x14000000u | (static_cast<uint32_t>(rel >> 2) & 0x03FFFFFFu); // b imm26
        std::memcpy(out, &b, 4);
        return 4;
    }
    const uint32_t code[2] = {
        0x58000050u, // ldr x16, #8
        0xD61F0200u, // br  x16
    };
    std::memcpy(out, code, 8);
    uint64_t target = to;
    std::memcpy(out + 8, &target, 8);
    return 16;
}

long find_patch_room(const uint8_t *entry) {
    constexpr uint32_t kNop = 0xD503201Fu;
    constexpr uint32_t kBtiC = 0xD503245Fu;
    uint32_t words[5];
    std::memcpy(words, entry, sizeof words);
    long start = (words[0] == kBtiC) ? 1 : 0;
    for (long i = 0; i < 4; ++i)
        if (words[start + i] != kNop)
            return -1;
    return start * 4;
}

#else
#error "Architecture non prise en charge : seuls x86-64 et ARM64 le sont."
#endif

} // namespace hotswap
