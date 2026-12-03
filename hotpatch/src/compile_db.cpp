#include "hotswap/compile_db.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace fs = std::filesystem;

namespace hotswap {
namespace {

// Mini-parseur JSON : juste ce qu'il faut pour compile_commands.json
// (tableau d'objets dont les valeurs utiles sont des chaînes ou des tableaux de chaînes).
struct Json {
    enum class Type { Null, String, Array, Object, Other } type = Type::Null;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    const Json *get(const std::string &key) const {
        for (const auto &kv : obj)
            if (kv.first == key)
                return &kv.second;
        return nullptr;
    }
};

class Parser {
public:
    explicit Parser(const std::string &text) : s_(text) {}

    Json parse() {
        Json v = value();
        skip_ws();
        if (i_ != s_.size())
            fail("caractères en trop après la fin du document");
        return v;
    }

private:
    const std::string &s_;
    size_t i_ = 0;

    [[noreturn]] void fail(const std::string &what) const {
        throw std::runtime_error("JSON invalide (position " + std::to_string(i_) + ") : " + what);
    }

    void skip_ws() {
        while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\n' || s_[i_] == '\r' || s_[i_] == '\t'))
            ++i_;
    }

    char peek() {
        skip_ws();
        if (i_ >= s_.size())
            fail("fin de fichier inattendue");
        return s_[i_];
    }

    void expect(char c) {
        if (peek() != c)
            fail(std::string("'") + c + "' attendu");
        ++i_;
    }

    Json value() {
        char c = peek();
        if (c == '"') {
            Json v;
            v.type = Json::Type::String;
            v.str = string();
            return v;
        }
        if (c == '[')
            return array();
        if (c == '{')
            return object();
        // nombres, true, false, null : inutiles ici, on les saute.
        Json v;
        v.type = Json::Type::Other;
        while (i_ < s_.size() && s_[i_] != ',' && s_[i_] != ']' && s_[i_] != '}' && s_[i_] != ' ' &&
               s_[i_] != '\n' && s_[i_] != '\r' && s_[i_] != '\t')
            ++i_;
        return v;
    }

    static void append_utf8(std::string &out, unsigned cp) {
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

    std::string string() {
        expect('"');
        std::string out;
        while (true) {
            if (i_ >= s_.size())
                fail("chaîne non terminée");
            char c = s_[i_++];
            if (c == '"')
                return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i_ >= s_.size())
                fail("échappement incomplet");
            char e = s_[i_++];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                if (i_ + 4 > s_.size())
                    fail("\\u incomplet");
                append_utf8(out, static_cast<unsigned>(std::stoul(s_.substr(i_, 4), nullptr, 16)));
                i_ += 4;
                break;
            }
            default: fail("échappement inconnu");
            }
        }
    }

    Json array() {
        expect('[');
        Json v;
        v.type = Json::Type::Array;
        if (peek() == ']') {
            ++i_;
            return v;
        }
        while (true) {
            v.arr.push_back(value());
            char c = peek();
            ++i_;
            if (c == ']')
                return v;
            if (c != ',')
                fail("',' ou ']' attendu");
        }
    }

    Json object() {
        expect('{');
        Json v;
        v.type = Json::Type::Object;
        if (peek() == '}') {
            ++i_;
            return v;
        }
        while (true) {
            std::string key = string();
            expect(':');
            v.obj.emplace_back(std::move(key), value());
            char c = peek();
            ++i_;
            if (c == '}')
                return v;
            if (c != ',')
                fail("',' ou '}' attendu");
        }
    }
};

} // namespace

std::vector<std::string> split_command(const std::string &command) {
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
            while (++i < command.size() && command[i] != '\'')
                cur += command[i];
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
    if (in_word)
        out.push_back(cur);
    return out;
}

std::vector<CompileCommand> load_compile_db(const std::string &path) {
    std::ifstream in(path);
    if (!in)
        throw std::runtime_error("impossible d'ouvrir " + path);
    std::stringstream buf;
    buf << in.rdbuf();
    std::string text = buf.str();

    Json root = Parser(text).parse();
    if (root.type != Json::Type::Array)
        throw std::runtime_error(path + " : un tableau JSON est attendu");

    std::vector<CompileCommand> out;
    for (const Json &entry : root.arr) {
        const Json *dir = entry.get("directory");
        const Json *file = entry.get("file");
        if (!dir || !file || dir->type != Json::Type::String || file->type != Json::Type::String)
            continue;

        CompileCommand cc;
        cc.directory = dir->str;
        if (const Json *args = entry.get("arguments"); args && args->type == Json::Type::Array) {
            for (const Json &a : args->arr)
                cc.arguments.push_back(a.str);
        } else if (const Json *cmd = entry.get("command"); cmd && cmd->type == Json::Type::String) {
            cc.arguments = split_command(cmd->str);
        }
        if (cc.arguments.empty())
            continue;

        fs::path src(file->str);
        if (src.is_relative())
            src = fs::path(cc.directory) / src;
        std::error_code ec;
        fs::path canon = fs::weakly_canonical(src, ec);
        cc.file = (ec ? src : canon).string();
        out.push_back(std::move(cc));
    }
    return out;
}

} // namespace hotswap
