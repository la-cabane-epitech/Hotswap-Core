/**
 * @file compiler.hpp
 * @brief Recompiles one modified translation unit.
 */
#pragma once

#include "hotswap/compile_db.hpp"

#include <string>
#include <vector>

namespace hotswap {

/**
 * @brief Recompiles a TU with exactly the flags of the normal build.
 *
 * The original command from `compile_commands.json` is reused, with three
 * changes: `-fPIC` is added (the object goes into a shared library), depfile
 * options are removed, and the output goes to our own object file.
 */
class Compiler {
public:
    /**
     * @brief Command line used to recompile `cc` into `object`.
     * @param cc Entry of the compilation database.
     * @param object Path of the object file to produce.
     */
    static std::vector<std::string> arguments(const CompileCommand &cc, const std::string &object);

    /**
     * @brief Compiles `cc` into `object`.
     * @param error Filled with the compiler output on failure.
     * @return true on success.
     */
    bool compile(const CompileCommand &cc, const std::string &object, std::string &error) const;
};

} // namespace hotswap
