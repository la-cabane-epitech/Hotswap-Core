/**
 * @file jump.hpp
 * @brief Encodage du saut écrit à l'entrée d'une ancienne fonction (x86-64 et ARM64).
 *
 * Le programme cible est compilé avec `-fpatchable-function-entry`, qui réserve
 * des NOP à l'entrée de chaque fonction : 16 octets sur x86-64 (N=16) et
 * 4 instructions de 4 octets sur ARM64 (N=4). Le saut tient toujours dans
 * cette zone, donc on n'écrase jamais d'instructions utiles.
 */
#pragma once

#include <cstddef>
#include <cstdint>

namespace hotswap {

/** @brief Taille maximale d'un saut, et taille de la zone réservée exigée. */
constexpr size_t kPatchRoom = 16;

/**
 * @brief Encode un saut de `from` vers `to`.
 *
 * - x86-64 : `jmp rel32` (5 octets) si la cible est à ±2 Go, sinon
 *   `jmp [rip+0]` suivi de l'adresse absolue (14 octets).
 * - ARM64 : `b imm26` (4 octets) si la cible est à ±128 Mo, sinon
 *   `ldr x16, #8 ; br x16 ; .quad cible` (16 octets).
 *
 * @param out Tampon d'au moins kPatchRoom octets.
 * @param from Adresse où le saut sera écrit.
 * @param to Adresse de destination (la nouvelle version de la fonction).
 * @return Nombre d'octets écrits dans `out`.
 */
size_t encode_jump(uint8_t *out, uintptr_t from, uintptr_t to);

/**
 * @brief Cherche la zone de NOP réservée à l'entrée d'une fonction.
 *
 * Accepte un `endbr64` (x86-64) ou un `bti c` (ARM64) placé avant les NOP.
 *
 * @return Décalage depuis `entry` où écrire le saut, ou -1 si la fonction n'a
 *         pas été compilée avec `-fpatchable-function-entry`.
 */
long find_patch_room(const uint8_t *entry);

} // namespace hotswap
