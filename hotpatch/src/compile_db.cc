#include "hotswap/compile_db.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

namespace fs = std::filesystem;

namespace hotswap {
namespace {

// Minimal JSON value: just enough for compile_commands.json
// (an array of objects whose useful values are strings or arrays of strings).
struct Json {
  enum class Type { kNull, kString, kArray, kObject, kOther };
  Type type = Type::kNull;
  std::string str;
  std::vector<Json> arr;
  std::vector<std::pair<std::string, Json>> obj;
};

// Value of `key` in a JSON object, or nullptr.
const Json* FindKey(const Json& object, const std::string& key) {
  for (const auto& kv : object.obj)
    if (kv.first == key) return &kv.second;
  return nullptr;
}

// Recursive-descent parser. The first error stops parsing: every method then
// returns early, and error() tells what went wrong.
class Parser {
 public:
  explicit Parser(const std::string& text) : s_(text) {}

  // Parses the whole text. Check error() afterwards.
  Json Parse() {
    Json v = Value();
    SkipWhitespace();
    if (ok() && i_ != s_.size())
      Fail("caractères en trop après la fin du document");
    return v;
  }

  bool ok() const { return error_.empty(); }
  const std::string& error() const { return error_; }

 private:
  const std::string& s_;
  size_t i_ = 0;
  std::string error_;

  void Fail(const std::string& what) {
    if (ok())
      error_ = "JSON invalide (position " + std::to_string(i_) + ") : " + what;
    i_ = s_.size();  // nothing left to read: every loop stops
  }

  void SkipWhitespace() {
    while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\n' ||
                              s_[i_] == '\r' || s_[i_] == '\t'))
      ++i_;
  }

  // Next significant character, or '\0' at the end (after reporting it).
  char Peek() {
    SkipWhitespace();
    if (i_ >= s_.size()) {
      Fail("fin de fichier inattendue");
      return '\0';
    }
    return s_[i_];
  }

  bool Expect(char c) {
    if (Peek() != c) {
      Fail(std::string("'") + c + "' attendu");
      return false;
    }
    ++i_;
    return true;
  }

  Json Value() {
    char c = Peek();
    if (c == '"') {
      Json v;
      v.type = Json::Type::kString;
      v.str = String();
      return v;
    }
    if (c == '[') return Array();
    if (c == '{') return Object();
    // numbers, true, false, null: not needed here, skipped.
    Json v;
    v.type = Json::Type::kOther;
    while (i_ < s_.size() && s_[i_] != ',' && s_[i_] != ']' && s_[i_] != '}' &&
           s_[i_] != ' ' && s_[i_] != '\n' && s_[i_] != '\r' && s_[i_] != '\t')
      ++i_;
    return v;
  }

  static void AppendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
      out += static_cast<char>(cp);
    } else if (cp < 0x800) {
      out += static_cast<char>(0xC0 | (cp >> 6));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      out += static_cast<char>(0xE0 | (cp >> 12));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    }
  }

  // Reads the 4 hex digits of a \u escape.
  bool ReadHex4(uint32_t& cp) {
    if (i_ + 4 > s_.size()) {
      Fail("\\u incomplet");
      return false;
    }
    cp = 0;
    for (int k = 0; k < 4; ++k) {
      char h = s_[i_++];
      int digit = (h >= '0' && h <= '9')   ? h - '0'
                  : (h >= 'a' && h <= 'f') ? h - 'a' + 10
                  : (h >= 'A' && h <= 'F') ? h - 'A' + 10
                                           : -1;
      if (digit < 0) {
        Fail("\\u invalide");
        return false;
      }
      cp = cp * 16 + static_cast<uint32_t>(digit);
    }
    return true;
  }

  std::string String() {
    std::string out;
    if (!Expect('"')) return out;
    while (ok()) {
      if (i_ >= s_.size()) {
        Fail("chaîne non terminée");
        break;
      }
      char c = s_[i_++];
      if (c == '"') return out;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (i_ >= s_.size()) {
        Fail("échappement incomplet");
        break;
      }
      char e = s_[i_++];
      switch (e) {
        case '"':
          out += '"';
          break;
        case '\\':
          out += '\\';
          break;
        case '/':
          out += '/';
          break;
        case 'b':
          out += '\b';
          break;
        case 'f':
          out += '\f';
          break;
        case 'n':
          out += '\n';
          break;
        case 'r':
          out += '\r';
          break;
        case 't':
          out += '\t';
          break;
        case 'u': {
          uint32_t cp = 0;
          if (ReadHex4(cp)) AppendUtf8(out, cp);
          break;
        }
        default:
          Fail("échappement inconnu");
      }
    }
    return out;
  }

  Json Array() {
    Json v;
    v.type = Json::Type::kArray;
    if (!Expect('[')) return v;
    if (Peek() == ']') {
      ++i_;
      return v;
    }
    while (ok()) {
      v.arr.push_back(Value());
      char c = Peek();
      if (!ok()) break;
      ++i_;
      if (c == ']') return v;
      if (c != ',') Fail("',' ou ']' attendu");
    }
    return v;
  }

  Json Object() {
    Json v;
    v.type = Json::Type::kObject;
    if (!Expect('{')) return v;
    if (Peek() == '}') {
      ++i_;
      return v;
    }
    while (ok()) {
      std::string key = String();
      if (!Expect(':')) break;
      v.obj.emplace_back(std::move(key), Value());
      char c = Peek();
      if (!ok()) break;
      ++i_;
      if (c == '}') return v;
      if (c != ',') Fail("',' ou '}' attendu");
    }
    return v;
  }
};

}  // namespace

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

  Parser parser(text);
  Json root = parser.Parse();
  if (!parser.ok()) {
    error = path + " : " + parser.error();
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
