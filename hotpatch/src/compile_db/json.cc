#include "hotswap/compile_db/json.h"

#include <cstdint>
#include <utility>

#include "hotswap/error.h"

namespace hotswap {
namespace {

// Recursive-descent parser. The first error throws: there is no partial
// result to check.
class Parser {
 public:
  explicit Parser(const std::string& text) : s_(text) {}

  // Parses the whole text.
  Json Parse() {
    Json v = Value();
    SkipWhitespace();
    if (i_ != s_.size()) Fail("caractères en trop après la fin du document");
    return v;
  }

 private:
  const std::string& s_;
  size_t i_ = 0;

  [[noreturn]] void Fail(const std::string& what) const {
    throw Error("JSON invalide (position " + std::to_string(i_) +
                ") : " + what);
  }

  void SkipWhitespace() {
    while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\n' ||
                              s_[i_] == '\r' || s_[i_] == '\t'))
      ++i_;
  }

  // Next significant character.
  char Peek() {
    SkipWhitespace();
    if (i_ >= s_.size()) Fail("fin de fichier inattendue");
    return s_[i_];
  }

  void Expect(char c) {
    if (Peek() != c) Fail(std::string("'") + c + "' attendu");
    ++i_;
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
  uint32_t ReadHex4() {
    if (i_ + 4 > s_.size()) Fail("\\u incomplet");
    uint32_t cp = 0;
    for (int k = 0; k < 4; ++k) {
      char h = s_[i_++];
      int digit = (h >= '0' && h <= '9')   ? h - '0'
                  : (h >= 'a' && h <= 'f') ? h - 'a' + 10
                  : (h >= 'A' && h <= 'F') ? h - 'A' + 10
                                           : -1;
      if (digit < 0) Fail("\\u invalide");
      cp = cp * 16 + static_cast<uint32_t>(digit);
    }
    return cp;
  }

  std::string String() {
    std::string out;
    Expect('"');
    while (true) {
      if (i_ >= s_.size()) Fail("chaîne non terminée");
      char c = s_[i_++];
      if (c == '"') return out;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (i_ >= s_.size()) Fail("échappement incomplet");
      switch (s_[i_++]) {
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
        case 'u':
          AppendUtf8(out, ReadHex4());
          break;
        default:
          Fail("échappement inconnu");
      }
    }
  }

  Json Array() {
    Json v;
    v.type = Json::Type::kArray;
    Expect('[');
    if (Peek() == ']') {
      ++i_;
      return v;
    }
    while (true) {
      v.arr.push_back(Value());
      char c = Peek();
      ++i_;
      if (c == ']') return v;
      if (c != ',') Fail("',' ou ']' attendu");
    }
  }

  Json Object() {
    Json v;
    v.type = Json::Type::kObject;
    Expect('{');
    if (Peek() == '}') {
      ++i_;
      return v;
    }
    while (true) {
      std::string key = String();
      Expect(':');
      v.obj.emplace_back(std::move(key), Value());
      char c = Peek();
      ++i_;
      if (c == '}') return v;
      if (c != ',') Fail("',' ou '}' attendu");
    }
  }
};

}  // namespace

Json ParseJson(const std::string& text) { return Parser(text).Parse(); }
const Json* FindKey(const Json& object, const std::string& key) {
  for (const auto& kv : object.obj)
    if (kv.first == key) return &kv.second;
  return nullptr;
}

}  // namespace hotswap
