#include "hotswap/compile_db/compile_db.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

#include "hotswap/compile_db/json.h"

namespace fs = std::filesystem;

namespace hotswap {

std::vector<std::string> SplitCommand(const std::string& command) {
  std::vector<std::string> out;
  std::string cur;
  bool in_word = false;
  for (size_t i = 0; i < command.size(); ++i) {
    char c = command[i];
    if (c == ' ' || c == '\t' || c == '\n') {
      if (in_word) {
        out.push_back(cur);
        cur.clear();
        in_word = false;
      }
      continue;
    }
    in_word = true;
    if (c == '\\' && i + 1 < command.size()) {
      cur += command[++i];
    } else if (c == '\'') {
      while (++i < command.size() && command[i] != '\'') cur += command[i];
    } else if (c == '"') {
      while (++i < command.size() && command[i] != '"') {
        if (command[i] == '\\' && i + 1 < command.size() &&
            (command[i + 1] == '"' || command[i + 1] == '\\'))
          ++i;
        cur += command[i];
      }
    } else {
      cur += c;
    }
  }
  if (in_word) out.push_back(cur);
  return out;
}

bool LoadCompileDb(const std::string& path, std::vector<CompileCommand>& out,
                   std::string& error) {
  std::ifstream in(path);
  if (!in) {
    error = "impossible d'ouvrir " + path;
    return false;
  }
  std::stringstream buf;
  buf << in.rdbuf();
  std::string text = buf.str();

  Json root;
  if (!ParseJson(text, root, error)) {
    error = path + " : " + error;
    return false;
  }
  if (root.type != Json::Type::kArray) {
    error = path + " : un tableau JSON est attendu";
    return false;
  }

  out.clear();
  for (const Json& entry : root.arr) {
    const Json* dir = FindKey(entry, "directory");
    const Json* file = FindKey(entry, "file");
    if (!dir || !file || dir->type != Json::Type::kString ||
        file->type != Json::Type::kString)
      continue;

    CompileCommand cc;
    cc.directory = dir->str;
    if (const Json* args = FindKey(entry, "arguments");
        args && args->type == Json::Type::kArray) {
      for (const Json& a : args->arr) cc.arguments.push_back(a.str);
    } else if (const Json* cmd = FindKey(entry, "command");
               cmd && cmd->type == Json::Type::kString) {
      cc.arguments = SplitCommand(cmd->str);
    }
    if (cc.arguments.empty()) continue;

    fs::path src(file->str);
    if (src.is_relative()) src = fs::path(cc.directory) / src;
    std::error_code ec;
    fs::path canon = fs::weakly_canonical(src, ec);
    cc.file = (ec ? src : canon).string();
    out.push_back(std::move(cc));
  }
  return true;
}

std::string FindCompileDb(const std::string& program) {
  std::error_code ec;
  if (program.find('/') != std::string::npos) {
    fs::path dir = fs::canonical(program, ec).parent_path();
    for (int depth = 0; !ec && depth < 4 && !dir.empty();
         ++depth, dir = dir.parent_path()) {
      if (fs::exists(dir / "compile_commands.json", ec))
        return (dir / "compile_commands.json").string();
      if (dir == dir.root_path()) break;
    }
  }
  for (const char* candidate :
       {"compile_commands.json", "build/compile_commands.json"})
    if (fs::exists(candidate, ec)) return candidate;
  return {};
}

}  // namespace hotswap
