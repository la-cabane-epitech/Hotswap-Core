/**
 * @file patch/jump.h
 * @brief Encoding of the jump written at the entry of an old function (x86-64
 * and ARM64).
 *
 * The target program is compiled with `-fpatchable-function-entry`, which
 * reserves NOPs at the entry of every function: 16 bytes on x86-64 (N=16) and
 * 4 instructions of 4 bytes on ARM64 (N=4). The jump always fits in that area,
 * so no useful instruction is ever overwritten.
 */
#ifndef HOTSWAP_PATCH_JUMP_H_
#define HOTSWAP_PATCH_JUMP_H_

#include <cstddef>
#include <cstdint>

namespace hotswap {

/** @brief Maximum size of a jump, and required size of the reserved area. */
constexpr size_t kPatchRoom = 16;

/**
 * @brief Encodes a jump from `from` to `to`.
 *
 * - x86-64: `jmp rel32` (5 bytes) if the target is within ±2 GB, otherwise
 *   `jmp [rip+0]` followed by the absolute address (14 bytes).
 * - ARM64: `b imm26` (4 bytes) if the target is within ±128 MB, otherwise
 *   `ldr x16, #8 ; br x16 ; .quad target` (16 bytes).
 *
 * @param out Buffer of at least kPatchRoom bytes.
 * @param from Address where the jump will be written.
 * @param to Destination address (the new version of the function).
 * @return Number of bytes written to `out`.
 */
size_t EncodeJump(uint8_t* out, uintptr_t from, uintptr_t to);

/**
 * @brief Finds the NOP area reserved at the entry of a function.
 *
 * Accepts an `endbr64` (x86-64) or a `bti c` (ARM64) placed before the NOPs.
 *
 * @return Offset from `entry` where the jump must be written, or -1 if the
 *         function was not compiled with `-fpatchable-function-entry`.
 */
int64_t FindPatchRoom(const uint8_t* entry);

}  // namespace hotswap

#endif  // HOTSWAP_PATCH_JUMP_H_
