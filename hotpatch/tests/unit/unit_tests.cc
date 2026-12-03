// Unit tests of the components that can be checked without starting a
// process: launcher options and compile_commands.json discovery.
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

#include "hotswap/cli.h"
#include "hotswap/compile_db.h"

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
  void Touch(const fs::path& relative) const {
    fs::create_directories((path_ / relative).parent_path());
    std::ofstream(path_ / relative).put('\n');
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
