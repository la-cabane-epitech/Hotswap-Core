/**
 * @file symbols.hpp
 * @brief Reads the symbol table of a recompiled object file.
 */
#pragma once

#include <string>
#include <vector>

namespace hotswap {

/** @brief What a recompiled object contains. */
struct ObjectSymbols {
    std::vector<std::string> functions;   ///< Global non-weak functions: to redirect.
    std::vector<std::string> fresh_state; ///< Variables the patch gets its own fresh copy of (demangled).
};

/**
 * @brief Lists the symbols of `object` with `nm`.
 *
 * Weak symbols (inline functions, templates, statics defined in headers) are
 * left out: the loader merges them with the program's, so they need neither a
 * redirect nor a warning. Bookkeeping symbols (guard variables, vtables,
 * typeinfo…) are left out of `fresh_state`.
 *
 * @param error Filled in if `nm` fails.
 */
ObjectSymbols read_symbols(const std::string &object, std::string &error);

/** @brief Demangles a C++ name; returns it unchanged if it is not mangled. */
std::string demangle(const std::string &name);

} // namespace hotswap
