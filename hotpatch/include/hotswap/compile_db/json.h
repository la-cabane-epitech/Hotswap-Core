/**
 * @file compile_db/json.h
 * @brief Minimal JSON reader, without dependencies and without exceptions.
 *
 * Just enough for `compile_commands.json`: strings (with every escape,
 * `\uXXXX` included), arrays and objects are kept; numbers, booleans and
 * `null` are accepted but their value is not kept (Json::Type::kOther).
 *
 * Written by hand so the agent, which is injected into any program, carries
 * no third-party library that could clash with the program's own.
 */
#ifndef HOTSWAP_COMPILE_DB_JSON_H_
#define HOTSWAP_COMPILE_DB_JSON_H_

#include <string>
#include <utility>
#include <vector>

namespace hotswap {

/** @brief One JSON value. */
struct Json {
  /** @brief Kind of value. */
  enum class Type { kNull, kString, kArray, kObject, kOther };
  Type type = Type::kNull;                        ///< Kind of value.
  std::string str;                                ///< Text of a kString.
  std::vector<Json> arr;                          ///< Elements of a kArray.
  std::vector<std::pair<std::string, Json>> obj;  ///< Members of a kObject.
};

/**
 * @brief Parses a whole JSON document.
 * @param text The document.
 * @param out Filled with the root value on success.
 * @param error On failure, the first error and its position, e.g.
 *        `JSON invalide (position 16) : fin de fichier inattendue`.
 * @return true on success.
 */
bool ParseJson(const std::string& text, Json& out, std::string& error);

/**
 * @brief Value of `key` in a JSON object.
 * @return The value, or nullptr if `object` has no such member.
 */
const Json* FindKey(const Json& object, const std::string& key);

}  // namespace hotswap

#endif  // HOTSWAP_COMPILE_DB_JSON_H_
