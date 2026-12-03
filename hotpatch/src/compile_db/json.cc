#include "hotswap/compile_db/json.h"

#include <cstdint>
#include <utility>

namespace hotswap {
namespace {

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

bool ParseJson(const std::string& text, Json& out, std::string& error) {
  Parser parser(text);
  out = parser.Parse();
  if (!parser.ok()) {
    error = parser.error();
    return false;
  }
  return true;
}

const Json* FindKey(const Json& object, const std::string& key) {
  for (const auto& kv : object.obj)
    if (kv.first == key) return &kv.second;
  return nullptr;
}

}  // namespace hotswap
