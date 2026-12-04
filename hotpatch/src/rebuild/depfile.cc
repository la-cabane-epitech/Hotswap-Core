#include "hotswap/rebuild/depfile.h"

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "hotswap/error.h"

namespace fs = std::filesystem;

namespace hotswap {
namespace {

bool IsBlank(char c) { return c == ' ' || c == '\t'; }

// Same normalization as the sources of LoadCompileDb(), so that a header can
// be compared with a source path.
std::string Absolute(const std::string& word, const std::string& directory) {
  fs::path p(word);
  if (p.is_relative()) p = fs::path(directory) / p;
  std::error_code ec;
  fs::path canon = fs::weakly_canonical(p, ec);
  return (ec ? p.lexically_normal() : canon).string();
}

}  // namespace

std::vector<std::string> ParseDepfile(const std::string& text,
                                      const std::string& directory) {
  std::vector<std::string> out;
  std::set<std::string> seen;
  std::string word;
  bool in_targets = true;  // before the ':' of the current rule

  auto end_word = [&] {
    if (!word.empty() && !in_targets) {
      std::string path = Absolute(word, directory);
      if (seen.insert(path).second) out.push_back(path);
    }
    word.clear();
  };

  const size_t n = text.size();
  for (size_t i = 0; i < n; ++i) {
    const char c = text[i];
    const char next = i + 1 < n ? text[i + 1] : '\0';
    if (c == '\\' &&
        (next == '\n' || (next == '\r' && i + 2 < n && text[i + 2] == '\n'))) {
      end_word();  // line continuation: same rule
      i += next == '\n' ? 1 : 2;
    } else if (c == '\\' && (IsBlank(next) || next == '#')) {
      word += next;
      ++i;
    } else if (c == '$' && next == '$') {
      word += '$';
      ++i;
    } else if (IsBlank(c) || c == '\r') {
      end_word();
    } else if (c == '\n') {
      end_word();
      in_targets = true;  // a new rule starts
    } else if (c == ':' && in_targets &&
               (next == '\0' || IsBlank(next) || next == '\n' ||
                next == '\r')) {
      end_word();  // the target is dropped
      in_targets = false;
    } else {
      word += c;
    }
  }
  end_word();
  return out;
}

std::vector<std::string> ReadDepfile(const std::string& path,
                                     const std::string& directory) {
  std::ifstream in(path);
  if (!in) throw Error("impossible d'ouvrir " + path);
  std::stringstream buf;
  buf << in.rdbuf();
  return ParseDepfile(buf.str(), directory);
}

}  // namespace hotswap
