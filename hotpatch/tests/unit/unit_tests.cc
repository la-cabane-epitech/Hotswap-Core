// Unit tests of the components that can be checked without starting a
// process: launcher options, the JSON reader, and compile_commands.json
// discovery and loading.
//
// Minimal harness on purpose (no external dependency): each TEST registers a
// function, EXPECT_* records failures, main() runs them all and returns 1 if
// any failed.
#include <stdlib.h>
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "hotswap/compile_db/compile_db.h"
#include "hotswap/compile_db/json.h"
#include "hotswap/launcher/cli.h"

namespace fs = std::filesystem;

namespace {

struct TestCase {
  const char* name;
  void (*body)();
};

std::vector<TestCase>& Registry() {
  static auto* tests = new std::vector<TestCase>();
  return *tests;
}

int failures = 0;

struct Registrar {
  Registrar(const char* name, void (*body)()) {
    Registry().push_back({name, body});
  }
};

#define TEST(name)                                  \
  void name();                                      \
  const Registrar name##_registrar(#name, &(name)); \
  void name()

#define EXPECT_TRUE(cond)                                                \
  do {                                                                   \
    if (!(cond)) {                                                       \
      std::fprintf(stderr, "  %s:%d: expected %s\n", __FILE__, __LINE__, \
                   #cond);                                               \
      ++failures;                                                        \
    }                                                                    \
  } while (0)

#define EXPECT_EQ(a, b) EXPECT_TRUE((a) == (b))

// Parses a command line given as a list of words.
bool Parse(std::vector<const char*> args, hotswap::LauncherOptions& options) {
  return hotswap::ParseArgs(static_cast<int>(args.size()), args.data(),
                            options);
}

// Fresh temporary directory, removed at the end of the test.
class TempDir {
 public:
  TempDir() {
    std::string tmpl =
        (fs::temp_directory_path() / "hotswap-unit-XXXXXX").string();
    path_ = fs::canonical(mkdtemp(tmpl.data()));
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path_, ec);
  }
  const fs::path& path() const { return path_; }

  // Creates an empty file (and its parent directories).
  void Touch(const fs::path& relative) const { Write(relative, "\n"); }

  // Creates a file with the given content (and its parent directories).
  void Write(const fs::path& relative, const std::string& content) const {
    fs::create_directories((path_ / relative).parent_path());
    std::ofstream(path_ / relative) << content;
  }

 private:
  fs::path path_;
};

// Changes the current directory for the duration of a scope.
class ScopedChdir {
 public:
  explicit ScopedChdir(const fs::path& dir) : previous_(fs::current_path()) {
    fs::current_path(dir);
  }
  ~ScopedChdir() { fs::current_path(previous_); }

 private:
  fs::path previous_;
};

// ---------- ParseArgs ----------

TEST(ParseArgsProgramOnly) {
  hotswap::LauncherOptions o;
  EXPECT_TRUE(Parse({"hotswap", "./game"}, o));
  EXPECT_EQ(o.program_index, 1);
  EXPECT_TRUE(o.compile_db.empty());
  EXPECT_TRUE(!o.verbose);
}

TEST(ParseArgsAllOptions) {
  hotswap::LauncherOptions o;
  EXPECT_TRUE(
      Parse({"hotswap", "-v", "-p", "db.json", "--", "./game", "-x"}, o));
  EXPECT_TRUE(o.verbose);
  EXPECT_EQ(o.compile_db, "db.json");
  EXPECT_EQ(o.program_index, 5);
}

TEST(ParseArgsProgramArgumentsAreNotOptions) {
  hotswap::LauncherOptions o;
  EXPECT_TRUE(Parse({"hotswap", "./game", "-v", "-p", "x"}, o));
  EXPECT_EQ(o.program_index, 1);
  EXPECT_TRUE(!o.verbose);
  EXPECT_TRUE(o.compile_db.empty());
}

TEST(ParseArgsDashDashAllowsProgramStartingWithDash) {
  hotswap::LauncherOptions o;
  EXPECT_TRUE(Parse({"hotswap", "--", "-weird-name"}, o));
  EXPECT_EQ(o.program_index, 2);
}

TEST(ParseArgsRejectsInvalidCommandLines) {
  hotswap::LauncherOptions o;
  EXPECT_TRUE(!Parse({"hotswap"}, o));                   // no program
  EXPECT_TRUE(!Parse({"hotswap", "--"}, o));             // no program
  EXPECT_TRUE(!Parse({"hotswap", "-v"}, o));             // no program
  EXPECT_TRUE(!Parse({"hotswap", "-p"}, o));             // -p without value
  EXPECT_TRUE(!Parse({"hotswap", "-z", "./game"}, o));   // unknown option
  EXPECT_TRUE(!Parse({"hotswap", "-p", "db.json"}, o));  // no program
}

// ---------- FindCompileDb ----------

TEST(FindCompileDbWalksUpFromTheBinary) {
  TempDir tmp;
  tmp.Touch("build/compile_commands.json");
  tmp.Touch("build/bin/game");
  EXPECT_EQ(hotswap::FindCompileDb((tmp.path() / "build/bin/game").string()),
            (tmp.path() / "build/compile_commands.json").string());
}

TEST(FindCompileDbPrefersTheClosestDirectory) {
  TempDir tmp;
  tmp.Touch("compile_commands.json");
  tmp.Touch("build/compile_commands.json");
  tmp.Touch("build/game");
  EXPECT_EQ(hotswap::FindCompileDb((tmp.path() / "build/game").string()),
            (tmp.path() / "build/compile_commands.json").string());
}

TEST(FindCompileDbStopsAfterFourLevels) {
  TempDir tmp;
  tmp.Touch("compile_commands.json");
  tmp.Touch("a/b/c/d/game");         // 5 levels below the database
  ScopedChdir cd(tmp.path() / "a");  // nothing in ./ or ./build/ either
  EXPECT_EQ(hotswap::FindCompileDb((tmp.path() / "a/b/c/d/game").string()), "");
}

TEST(FindCompileDbFallsBackToTheCurrentDirectory) {
  TempDir tmp;
  tmp.Touch("build/compile_commands.json");
  ScopedChdir cd(tmp.path());
  // A bare name is looked up in PATH by execvp: no directory to walk up from.
  EXPECT_EQ(hotswap::FindCompileDb("game"), "build/compile_commands.json");
}

TEST(FindCompileDbReturnsEmptyWhenNothingIsFound) {
  TempDir tmp;
  tmp.Touch("bin/game");
  ScopedChdir cd(tmp.path());
  EXPECT_EQ(hotswap::FindCompileDb((tmp.path() / "bin/game").string()), "");
}

// ---------- ParseJson ----------

// Parses `text`, expecting success.
hotswap::Json ParseOk(const std::string& text) {
  hotswap::Json root;
  std::string error;
  EXPECT_TRUE(hotswap::ParseJson(text, root, error));
  EXPECT_EQ(error, "");
  return root;
}

// Parses `text`, expecting a failure; returns the error message.
std::string ParseError(const std::string& text) {
  hotswap::Json root;
  std::string error;
  EXPECT_TRUE(!hotswap::ParseJson(text, root, error));
  return error;
}

bool Contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

TEST(ParseJsonStringsArraysAndObjects) {
  using Type = hotswap::Json::Type;
  hotswap::Json root =
      ParseOk(R"({"a": "x", "b": ["1", "2"], "c": {"d": "e"}})");
  EXPECT_TRUE(root.type == Type::kObject);
  EXPECT_EQ(root.obj.size(), 3u);
  const hotswap::Json* a = hotswap::FindKey(root, "a");
  EXPECT_TRUE(a && a->type == Type::kString && a->str == "x");
  const hotswap::Json* b = hotswap::FindKey(root, "b");
  EXPECT_TRUE(b && b->type == Type::kArray && b->arr.size() == 2 &&
              b->arr[1].str == "2");
  const hotswap::Json* c = hotswap::FindKey(root, "c");
  const hotswap::Json* d = c ? hotswap::FindKey(*c, "d") : nullptr;
  EXPECT_TRUE(d && d->str == "e");
  EXPECT_TRUE(hotswap::FindKey(root, "missing") == nullptr);
}

TEST(ParseJsonEscapes) {
  hotswap::Json root = ParseOk(R"("q\"b\\s\/n\nt\tué")");
  EXPECT_EQ(root.str, "q\"b\\s/n\nt\tu\xC3\xA9");  // é is U+00E9 in UTF-8
}

TEST(ParseJsonKeepsOnlyTheUsefulValues) {
  using Type = hotswap::Json::Type;
  hotswap::Json root = ParseOk("[1, -2.5e3, true, false, null, \"x\"]");
  EXPECT_EQ(root.arr.size(), 6u);
  EXPECT_TRUE(root.arr[0].type == Type::kOther);
  EXPECT_TRUE(root.arr[4].type == Type::kOther);
  EXPECT_EQ(root.arr[5].str, "x");
}

TEST(ParseJsonWhitespaceAndEmptyContainers) {
  EXPECT_EQ(ParseOk(" \n\t[ ] \r\n").arr.size(), 0u);
  EXPECT_EQ(ParseOk("{}").obj.size(), 0u);
  EXPECT_EQ(ParseOk("[[], {}]").arr.size(), 2u);
}

TEST(ParseJsonReportsTheFirstErrorAndItsPosition) {
  EXPECT_EQ(ParseError(R"(["a")"),
            "JSON invalide (position 4) : fin de fichier inattendue");
  EXPECT_EQ(ParseError("[] x"),
            "JSON invalide (position 3) : caractères en trop après la fin "
            "du document");
  EXPECT_TRUE(Contains(ParseError(""), "fin de fichier inattendue"));
  EXPECT_TRUE(Contains(ParseError(R"(["a" "b"])"), "',' ou ']' attendu"));
  EXPECT_TRUE(Contains(ParseError(R"({"a" "b"})"), "':' attendu"));
  EXPECT_TRUE(Contains(ParseError(R"({"a": "b" "c"})"), "',' ou '}' attendu"));
  EXPECT_TRUE(Contains(ParseError(R"("\u00zz")"), "\\u invalide"));
  EXPECT_TRUE(Contains(ParseError(R"("\u00")"), "\\u incomplet"));
  EXPECT_TRUE(Contains(ParseError(R"("\q")"), "échappement inconnu"));
  EXPECT_TRUE(Contains(ParseError(R"("abc)"), "chaîne non terminée"));
}

// ---------- SplitCommand ----------

using Words = std::vector<std::string>;

TEST(SplitCommandSimpleWords) {
  EXPECT_EQ(hotswap::SplitCommand("cc -c a.c"), Words({"cc", "-c", "a.c"}));
  EXPECT_EQ(hotswap::SplitCommand("  cc \t -c\n a.c  "),
            Words({"cc", "-c", "a.c"}));
  EXPECT_EQ(hotswap::SplitCommand(""), Words());
  EXPECT_EQ(hotswap::SplitCommand("   "), Words());
}

TEST(SplitCommandQuotesAndEscapes) {
  EXPECT_EQ(hotswap::SplitCommand(R"(cc -I"/my dir/inc" -c a.c)"),
            Words({"cc", "-I/my dir/inc", "-c", "a.c"}));
  EXPECT_EQ(hotswap::SplitCommand(R"(cc "-DNAME=\"a b\"")"),
            Words({"cc", "-DNAME=\"a b\""}));
  EXPECT_EQ(hotswap::SplitCommand(R"(cc '-DX=a b' '\n')"),
            Words({"cc", "-DX=a b", "\\n"}));  // no escape inside '...'
  EXPECT_EQ(hotswap::SplitCommand(R"(cc /my\ dir/a.c)"),
            Words({"cc", "/my dir/a.c"}));
  EXPECT_EQ(hotswap::SplitCommand(R"(cc "")"), Words({"cc", ""}));
}

// ---------- LoadCompileDb ----------

TEST(LoadCompileDbReadsBothCommandForms) {
  TempDir tmp;
  tmp.Write("db.json", R"([
    {"directory": ")" + tmp.path().string() +
                           R"(",
     "file": "src/a.c", "command": "cc -c src/a.c"},
    {"directory": "/elsewhere", "file": "/abs/b.c",
     "arguments": ["cc", "-c", "/abs/b.c"]},
    {"directory": "/no/file/field", "command": "cc -c c.c"},
    {"directory": "/empty", "file": "/abs/d.c", "command": ""}
  ])");
  std::vector<hotswap::CompileCommand> db;
  std::string error;
  EXPECT_TRUE(
      hotswap::LoadCompileDb((tmp.path() / "db.json").string(), db, error));
  EXPECT_EQ(db.size(), 2u);  // entries without a file or a command skipped
  if (db.size() == 2) {
    EXPECT_EQ(db[0].file, (tmp.path() / "src/a.c").string());  // made absolute
    EXPECT_EQ(db[0].arguments, Words({"cc", "-c", "src/a.c"}));
    EXPECT_EQ(db[1].directory, "/elsewhere");
    EXPECT_EQ(db[1].arguments, Words({"cc", "-c", "/abs/b.c"}));
  }
}

TEST(LoadCompileDbReportsErrors) {
  TempDir tmp;
  std::vector<hotswap::CompileCommand> db;
  std::string error;
  const std::string missing = (tmp.path() / "missing.json").string();
  EXPECT_TRUE(!hotswap::LoadCompileDb(missing, db, error));
  EXPECT_EQ(error, "impossible d'ouvrir " + missing);

  tmp.Write("bad.json", "[{");
  const std::string bad = (tmp.path() / "bad.json").string();
  EXPECT_TRUE(!hotswap::LoadCompileDb(bad, db, error));
  EXPECT_TRUE(Contains(error, bad + " : JSON invalide"));

  tmp.Write("object.json", "{}");
  const std::string object = (tmp.path() / "object.json").string();
  EXPECT_TRUE(!hotswap::LoadCompileDb(object, db, error));
  EXPECT_EQ(error, object + " : un tableau JSON est attendu");
}

}  // namespace

int main() {
  for (const TestCase& test : Registry()) {
    const int before = failures;
    test.body();
    std::fprintf(stderr, "%s %s\n", failures == before ? "[ OK ]" : "[FAIL]",
                 test.name);
  }
  std::fprintf(stderr, "%zu tests, %d failed expectation(s)\n",
               Registry().size(), failures);
  return failures == 0 ? 0 : 1;
}
