#include "hotswap/patch/loader.h"

#include <dlfcn.h>

#include "hotswap/error.h"

namespace hotswap {

uint8_t* LoadedPatch::Find(const std::string& symbol) const {
  return static_cast<uint8_t*>(dlsym(handle_, symbol.c_str()));
}

LoadedPatch Loader::Load(const std::string& library) const {
  void* handle = dlopen(library.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!handle) throw Error(std::string("dlopen a échoué : ") + dlerror());
  return LoadedPatch(handle);
}

}  // namespace hotswap
