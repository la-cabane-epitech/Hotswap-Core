// Unit tests of the components that can be checked without starting a
// process: launcher options, the JSON reader, compile_commands.json discovery
// and loading, depfiles, the compiler command lines and the file watcher.
//
// Minimal harness on purpose (no external dependency): each TEST registers a
// function, EXPECT_* records failures, main() runs them all and returns 1 if
// any failed. An exception escaping a test counts as a failure.
#include <stdlib.h>
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "hotswap/compile_db/compile_db.h"
#include "hotswap/compile_db/json.h"
#include "hotswap/error.h"
#include "hotswap/launcher/cli.h"
#include "hotswap/rebuild/compiler.h"
#include "hotswap/rebuild/depfile.h"
#include "hotswap/rebuild/file_watcher.h"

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

// Runs `statement`, expecting it to throw `Type`; `message` receives what().
#define EXPECT_THROW_MESSAGE(statement, Type, message)                     \
  do {                                                                     \
    message.clear();                                                       \
    try {                                                                  \
      statement;                                                           \
      std::fprintf(stderr, "  %s:%d: expected %s to throw %s\n", __FILE__, \
                   __LINE__, #statement, #Type);                           \
      ++failures;                                                          \
    } catch (const Type& e) {                                              \
      message = e.what();                                                  \
    }                                                                      \
  } while (0)

// Parses a command line given as a list of words.
hotswap::LauncherOptions Parse(std::vector<const char*> args) {
  return hotswap::ParseArgs(static_cast<int>(args.size()), args.data());
}

// Parses a command line expected to be rejected; returns the message.
std::string UsageErrorOf(std::vector<const char*> args) {
  std::string message;
  EXPECT_THROW_MESSAGE(Parse(args), hotswap::UsageError, message);
  return message;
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
  const hotswap::LauncherOptions o = Parse({"hotswap", "./game"});
  EXPECT_EQ(o.program_index, 1);
  EXPECT_TRUE(o.compile_db.empty());
  EXPECT_TRUE(!o.verbose);
}

TEST(ParseArgsAllOptions) {
  const hotswap::LauncherOptions o =
      Parse({"hotswap", "-v", "-p", "db.json", "--", "./game", "-x"});
  EXPECT_TRUE(o.verbose);
  EXPECT_EQ(o.compile_db, "db.json");
  EXPECT_EQ(o.program_index, 5);
}

TEST(ParseArgsProgramArgumentsAreNotOptions) {
  const hotswap::LauncherOptions o =
      Parse({"hotswap", "./game", "-v", "-p", "x"});
  EXPECT_EQ(o.program_index, 1);
  EXPECT_TRUE(!o.verbose);
  EXPECT_TRUE(o.compile_db.empty());
}

TEST(ParseArgsDashDashAllowsProgramStartingWithDash) {
  const hotswap::LauncherOptions o = Parse({"hotswap", "--", "-weird-name"});
  EXPECT_EQ(o.program_index, 2);
}

TEST(ParseArgsRejectsInvalidCommandLines) {
  EXPECT_EQ(UsageErrorOf({"hotswap"}), "aucun programme à lancer");
  EXPECT_EQ(UsageErrorOf({"hotswap", "--"}), "aucun programme à lancer");
  EXPECT_EQ(UsageErrorOf({"hotswap", "-v"}), "aucun programme à lancer");
  EXPECT_EQ(UsageErrorOf({"hotswap", "-p"}), "-p attend un chemin");
  EXPECT_EQ(UsageErrorOf({"hotswap", "-z", "./game"}), "option inconnue : -z");
  EXPECT_EQ(UsageErrorOf({"hotswap", "-p", "db.json"}),
            "aucun programme à lancer");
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
  return hotswap::ParseJson(text);
}

// Parses `text`, expecting a failure; returns the error message.
std::string ParseError(const std::string& text) {
  std::string message;
  EXPECT_THROW_MESSAGE(hotswap::ParseJson(text), hotswap::Error, message);
  return message;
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
  const std::vector<hotswap::CompileCommand> db =
      hotswap::LoadCompileDb((tmp.path() / "db.json").string());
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
  std::string error;
  const std::string missing = (tmp.path() / "missing.json").string();
  EXPECT_THROW_MESSAGE(hotswap::LoadCompileDb(missing), hotswap::Error, error);
  EXPECT_EQ(error, "impossible d'ouvrir " + missing);

  tmp.Write("bad.json", "[{");
  const std::string bad = (tmp.path() / "bad.json").string();
  EXPECT_THROW_MESSAGE(hotswap::LoadCompileDb(bad), hotswap::Error, error);
  EXPECT_TRUE(Contains(error, bad + " : JSON invalide"));

  tmp.Write("object.json", "{}");
  const std::string object = (tmp.path() / "object.json").string();
  EXPECT_THROW_MESSAGE(hotswap::LoadCompileDb(object), hotswap::Error, error);
  EXPECT_EQ(error, object + " : un tableau JSON est attendu");
}

// ---------- ParseDepfile ----------

TEST(ParseDepfileGccAndClangLayouts) {
  // GCC indents continuation lines with one space, Clang with two.
  const Words expected({"/src/a.c", "/src/a.h", "/inc/b.h"});
  EXPECT_EQ(hotswap::ParseDepfile("a.o: /src/a.c \\\n /src/a.h \\\n /inc/b.h\n",
                                  "/build"),
            expected);
  EXPECT_EQ(hotswap::ParseDepfile(
                "a.o: /src/a.c \\\n  /src/a.h \\\n  /inc/b.h\n", "/build"),
            expected);
  EXPECT_EQ(hotswap::ParseDepfile("a.o: /src/a.c /src/a.h \\\r\n /inc/b.h\r\n",
                                  "/build"),
            expected);  // CRLF
  EXPECT_EQ(hotswap::ParseDepfile("", "/build"), Words());
  EXPECT_EQ(hotswap::ParseDepfile("a.o:", "/build"), Words());
}

TEST(ParseDepfileResolvesRelativePaths) {
  EXPECT_EQ(hotswap::ParseDepfile("x.o: ../src/a.c inc/./a.h\n", "/p/build"),
            Words({"/p/src/a.c", "/p/build/inc/a.h"}));
}

TEST(ParseDepfileEscapes) {
  EXPECT_EQ(hotswap::ParseDepfile(R"(x: /my\ dir/a\#1.h /d/h$$.h)", "/"),
            Words({"/my dir/a#1.h", "/d/h$.h"}));
  // A backslash before anything else is part of the name.
  EXPECT_EQ(hotswap::ParseDepfile(R"(x: /d/a\b.h)", "/"), Words({"/d/a\\b.h"}));
}

TEST(ParseDepfileSeveralTargetsAndRules) {
  // Targets are dropped, -MP phony rules add nothing, duplicates appear once.
  EXPECT_EQ(hotswap::ParseDepfile("a.o a.d: /s/a.c /s/a.h\n"
                                  "/s/a.h:\n"
                                  "b.o: /s/b.c /s/a.h\n",
                                  "/"),
            Words({"/s/a.c", "/s/a.h", "/s/b.c"}));
  // A ':' inside a name is not the end of the targets.
  EXPECT_EQ(hotswap::ParseDepfile("a.o: /s/a:b.h\n", "/"), Words({"/s/a:b.h"}));
}

TEST(ReadDepfileReportsAMissingFile) {
  TempDir tmp;
  std::string error;
  const std::string missing = (tmp.path() / "missing.d").string();
  EXPECT_THROW_MESSAGE(hotswap::ReadDepfile(missing, "/"), hotswap::Error,
                       error);
  EXPECT_EQ(error, "impossible d'ouvrir " + missing);
}

// ---------- Compiler command lines ----------

hotswap::CompileCommand BuildCommand() {
  return {"/build", "/src/a.c",
          Words({"cc", "-I/inc", "-MD", "-MT", "a.o", "-MF", "a.o.d", "-O0",
                 "-o", "a.o", "-c", "/src/a.c"})};
}

TEST(CompilerArgumentsReplaceOutputsAndAddOurDepfile) {
  EXPECT_EQ(hotswap::Compiler::Arguments(BuildCommand(), "/tmp/x.o"),
            Words({"cc", "-I/inc", "-O0", "-c", "/src/a.c", "-fPIC", "-MMD",
                   "-MF", "/tmp/x.o.d", "-o", "/tmp/x.o"}));
  EXPECT_EQ(hotswap::Compiler::DepfileOf("/tmp/x.o"), "/tmp/x.o.d");
}

TEST(CompilerScanArgumentsOnlyRunThePreprocessor) {
  // No -c (Clang would warn it is unused), no object, only our depfile.
  EXPECT_EQ(
      hotswap::Compiler::ScanArguments(BuildCommand(), "/tmp/scan.d"),
      Words({"cc", "-I/inc", "-O0", "/src/a.c", "-MM", "-MF", "/tmp/scan.d"}));
}

// ---------- FileWatcher ----------

// Pretends `file` was saved: moves its modification time forward.
void Touch(const fs::path& file) {
  fs::last_write_time(file,
                      fs::last_write_time(file) + std::chrono::seconds(5));
}

// Names of the sources to recompile, with the file that triggered each one.
std::vector<std::pair<std::string, std::string>> Names(
    const std::vector<hotswap::FileWatcher::Change>& changes) {
  std::vector<std::pair<std::string, std::string>> out;
  for (const auto& c : changes)
    out.emplace_back(fs::path(c.command.file).filename().string(),
                     fs::path(c.trigger).filename().string());
  return out;
}

using Pairs = std::vector<std::pair<std::string, std::string>>;

struct WatchedProject {
  TempDir tmp;
  hotswap::FileWatcher watcher;

  WatchedProject() : watcher(Create(tmp)) {}

  std::string Path(const char* name) const {
    return (tmp.path() / name).string();
  }

  static std::vector<hotswap::CompileCommand> Create(const TempDir& tmp) {
    for (const char* f : {"a.c", "b.c", "a.h", "common.h", "new.h"})
      tmp.Touch(f);
    std::vector<hotswap::CompileCommand> db;
    for (const char* f : {"a.c", "b.c", "missing.c"})
      db.push_back({tmp.path().string(), (tmp.path() / f).string(),
                    Words({"cc", "-c", f})});
    return db;
  }
};

TEST(FileWatcherWatchesOnlyExistingSources) {
  WatchedProject p;
  EXPECT_EQ(p.watcher.size(), 2u);
  EXPECT_EQ(p.watcher.header_count(), 0u);
  EXPECT_TRUE(p.watcher.Changed().empty());
  Touch(p.Path("a.c"));
  EXPECT_EQ(Names(p.watcher.Changed()), Pairs({{"a.c", "a.c"}}));
  EXPECT_TRUE(p.watcher.Changed().empty());  // reported once
}

TEST(FileWatcherRecompilesEveryTuIncludingAHeader) {
  WatchedProject p;
  p.watcher.SetDependencies(p.Path("a.c"),
                            {p.Path("a.c"), p.Path("a.h"), p.Path("common.h")});
  p.watcher.SetDependencies(p.Path("b.c"), {p.Path("common.h")});
  EXPECT_EQ(p.watcher.header_count(), 2u);

  Touch(p.Path("a.h"));
  EXPECT_EQ(Names(p.watcher.Changed()), Pairs({{"a.c", "a.h"}}));
  Touch(p.Path("common.h"));
  EXPECT_EQ(Names(p.watcher.Changed()),
            Pairs({{"a.c", "common.h"}, {"b.c", "common.h"}}));

  // A TU is listed once, even if several of its files changed.
  Touch(p.Path("a.h"));
  Touch(p.Path("common.h"));
  EXPECT_EQ(Names(p.watcher.Changed()),
            Pairs({{"a.c", "a.h"}, {"b.c", "common.h"}}));
}

TEST(FileWatcherFollowsIncludesAddedAndRemoved) {
  WatchedProject p;
  p.watcher.SetDependencies(p.Path("a.c"), {p.Path("a.h"), p.Path("common.h")});
  p.watcher.SetDependencies(p.Path("b.c"), {p.Path("common.h")});

  // a.c now includes new.h instead of a.h; common.h is still used by both.
  p.watcher.SetDependencies(p.Path("a.c"),
                            {p.Path("new.h"), p.Path("common.h")});
  EXPECT_EQ(p.watcher.header_count(), 2u);
  Touch(p.Path("a.h"));
  EXPECT_TRUE(p.watcher.Changed().empty());
  Touch(p.Path("new.h"));
  EXPECT_EQ(Names(p.watcher.Changed()), Pairs({{"a.c", "new.h"}}));

  // Once no TU includes it any more, common.h is no longer watched.
  p.watcher.SetDependencies(p.Path("a.c"), {});
  p.watcher.SetDependencies(p.Path("b.c"), {});
  EXPECT_EQ(p.watcher.header_count(), 0u);
  Touch(p.Path("common.h"));
  EXPECT_TRUE(p.watcher.Changed().empty());
  // The sources themselves are always watched.
  Touch(p.Path("b.c"));
  EXPECT_EQ(Names(p.watcher.Changed()), Pairs({{"b.c", "b.c"}}));
}

TEST(FileWatcherIgnoresUnknownSourcesAndMissingHeaders) {
  WatchedProject p;
  p.watcher.SetDependencies(p.Path("other.c"), {p.Path("a.h")});
  p.watcher.SetDependencies(p.Path("a.c"), {p.Path("gone.h")});
  EXPECT_EQ(p.watcher.header_count(), 0u);
}

}  // namespace

int main() {
  for (const TestCase& test : Registry()) {
    const int before = failures;
    try {
      test.body();
    } catch (const std::exception& e) {
      std::fprintf(stderr, "  unexpected exception: %s\n", e.what());
      ++failures;
    }
    std::fprintf(stderr, "%s %s\n", failures == before ? "[ OK ]" : "[FAIL]",
                 test.name);
  }
  std::fprintf(stderr, "%zu tests, %d failed expectation(s)\n",
               Registry().size(), failures);
  return failures == 0 ? 0 : 1;
}
