#include "hotswap/patch/symbols.h"

#include <cxxabi.h>

#include <cstdlib>
#include <sstream>

#include "hotswap/platform/platform.h"
#include "hotswap/platform/process.h"

namespace hotswap {
namespace {

// Not user state: guard variables, vtables, typeinfo, internal symbols.
bool IsBookkeeping(const std::string& name) {
  for (const char* prefix : {"_ZGV", "_ZTV", "_ZTI", "_ZTS", "_ZTT", "__"})
    if (name.rfind(prefix, 0) == 0) return true;
  return name.find("__func__") != std::string::npos ||
         name.find('.') != std::string::npos ||
         name.find('$') !=
             std::string::npos;  // e.g. $tlv$init (thread_local on macOS)
}

}  // namespace

std::string Demangle(const std::string& name) {
  int status = 0;
  char* out = abi::__cxa_demangle(name.c_str(), nullptr, nullptr, &status);
  std::string s = (status == 0 && out) ? out : name;
  std::free(out);
  return s;
}

ObjectSymbols ReadSymbols(const std::string& object, std::string& error) {
  ObjectSymbols out;
  // On Linux nm gives weak symbols the types W/V/u, filtered below; on macOS
  // --no-weak is needed.
#if defined(__APPLE__)
  RunResult r = RunCommand({"nm", "--no-weak", object}, "");
#else
  RunResult r = RunCommand({"nm", object}, "");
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
    if (!(fields >> addr >> type >> raw) || type.size() != 1) continue;
#if defined(__APPLE__)
    if (raw.empty() || raw[0] != '_')
      continue;  // ltmp*, GCC_except_table*…: compiler-internal symbols
#endif
    const std::string name = platform::SymbolToDlsymName(raw);
    const char t = type[0];
    if (t == 'T') {
      out.functions.push_back(name);
    } else if (t == 'b' || t == 'd' || t == 's' ||
               (!platform::kGlobalsInterposed &&
                (t == 'B' || t == 'D' || t == 'S'))) {
      if (!IsBookkeeping(name)) out.fresh_state.push_back(Demangle(name));
    }
  }
  return out;
}

}  // namespace hotswap
