//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The IoC check: fails if anything outside the composition root and the adapters names a
// clock, a thread, a lock primitive, the environment, a process, a file write, a mapping or a
// watcher, or keeps static mutable state. Modelled on Lugh's node_ioc_check_test.cpp.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

struct Rule {
  const char* what;
  const char* pattern;
};

const std::vector<Rule> kRules = {
    {"a clock", R"(\b(steady_clock|system_clock|high_resolution_clock|gettimeofday|clock_gettime)\b|\btime\s*\(\s*(nullptr|NULL|0)?\s*\))"},
    {"the environment", R"(\b(getenv|setenv|unsetenv|getcwd|environ)\b)"},
    {"a thread", R"(\bstd::(thread|jthread|async)\b|\bthis_thread::|\bpthread_)"},
    {"a lock primitive", R"(\bstd::(mutex|recursive_mutex|shared_mutex|timed_mutex|lock_guard|unique_lock|scoped_lock|shared_lock|condition_variable)\b)"},
    {"a process", R"(\b(fork|vfork|popen|posix_spawnp?|execv[pe]?|execl[pe]?|waitpid)\s*\(|\bsystem\s*\()"},
    {"a file write or read", R"(\bstd::(ofstream|ifstream|fstream|filesystem)\b|\b(fopen|freopen|fwrite)\s*\(|\b::(open|write|rename|unlink|mkdir)\s*\()"},
    {"the standard streams", R"(\bstd::(cin|cout)\b|\b(stdin|stdout|STDIN_FILENO|STDOUT_FILENO)\b)"},
    {"a mapping", R"(\b(mmap|munmap)\s*\()"},
    {"a watcher", R"(\b(inotify_\w+|FSEvent\w*|kqueue)\b)"},
    {"a socket", R"(\b(socket|connect|bind|listen|accept)\s*\(\s*(AF_|PF_|\w+\s*,))"},
    {"a singleton", R"(\b(instance|get_instance|shared_instance)\s*\(\s*\))"},
    {"static mutable state", R"(\bstatic\s+(?!constexpr\b|const\b|inline\b|void\b|bool\b(?=\s+\w+\s*\())(std::)?[\w:<>, ]+?\s+\w+\s*(=|;|\{|\[))"},
};

// Files allowed to name what the rules forbid: the composition root and the adapters, plus the
// one annotated mutex wrapper.
const std::set<std::string> kAdapters = {
    "tools/argus.cpp",
    "argus/core/thread_safety.h",
};
const std::vector<std::string> kAdapterDirectories = {"argus/system/"};

std::string strip_comments_and_strings(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  enum { code, line_comment, block_comment, string, character, raw } state = code;
  std::string raw_end;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    const char next = i + 1 < text.size() ? text[i + 1] : '\0';
    switch (state) {
      case code:
        if (c == '/' && next == '/') {
          state = line_comment;
          ++i;
        } else if (c == '/' && next == '*') {
          state = block_comment;
          ++i;
        } else if (c == 'R' && next == '"' && (i == 0 || !std::isalnum(static_cast<unsigned char>(text[i - 1])))) {
          const auto open = text.find('(', i + 2);
          raw_end = ")" + text.substr(i + 2, open - i - 2) + "\"";
          state = raw;
          i = open;
          out += "\"\"";
        } else if (c == '"') {
          state = string;
          out += "\"\"";
        } else if (c == '\'') {
          state = character;
          out += "''";
        } else {
          out += c;
        }
        break;
      case line_comment:
        if (c == '\n') {
          state = code;
          out += c;
        }
        break;
      case block_comment:
        if (c == '*' && next == '/') {
          state = code;
          ++i;
        } else if (c == '\n') {
          out += c;
        }
        break;
      case string:
      case character:
        if (c == '\\') {
          ++i;
        } else if ((state == string && c == '"') || (state == character && c == '\'')) {
          state = code;
        } else if (c == '\n') {
          out += c;
        }
        break;
      case raw:
        if (text.compare(i, raw_end.size(), raw_end) == 0) {
          state = code;
          i += raw_end.size() - 1;
        } else if (c == '\n') {
          out += c;
        }
        break;
    }
  }
  return out;
}

bool exempt(const std::string& relative) {
  if (kAdapters.count(relative) > 0) return true;
  for (const auto& directory : kAdapterDirectories) {
    if (relative.compare(0, directory.size(), directory) == 0) return true;
  }
  return false;
}

std::vector<std::string> sources() {
  std::vector<std::string> out;
  const fs::path root = ARGUS_SOURCE_DIR;
  for (const char* top : {"argus", "tools"}) {
    for (const auto& entry : fs::recursive_directory_iterator(root / top)) {
      if (!entry.is_regular_file()) continue;
      const auto extension = entry.path().extension().string();
      if (extension != ".h" && extension != ".cpp") continue;
      const std::string relative = fs::relative(entry.path(), root).generic_string();
      // The tests and fuzz targets drive the real world on purpose.
      if (relative.rfind("argus/test/", 0) == 0 || relative.rfind("argus/fuzz/", 0) == 0) continue;
      out.push_back(relative);
    }
  }
  return out;
}

TEST(IocCheck, NothingOutsideTheRootAndAdaptersNamesTheWorld) {
  const auto files = sources();
  // Guards against the walk silently finding nothing.
  ASSERT_GE(files.size(), 15u);
  std::vector<std::pair<Rule, std::regex>> rules;
  for (const auto& rule : kRules) rules.emplace_back(rule, std::regex(rule.pattern, std::regex::ECMAScript));
  std::vector<std::string> violations;
  for (const auto& relative : files) {
    if (exempt(relative)) continue;
    std::ifstream in(fs::path(ARGUS_SOURCE_DIR) / relative);
    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::string code = strip_comments_and_strings(buffer.str());
    std::istringstream lines(code);
    std::string line;
    for (int number = 1; std::getline(lines, line); ++number) {
      for (const auto& [rule, pattern] : rules) {
        if (std::regex_search(line, pattern)) violations.push_back(relative + ":" + std::to_string(number) + " names " + rule.what + ": " + line);
      }
    }
  }
  std::string report;
  for (const auto& v : violations) report += v + "\n";
  EXPECT_TRUE(violations.empty()) << report;
}

TEST(IocCheck, TheRulesCatchWhatTheyAreFor) {
  const std::vector<std::pair<std::string, bool>> samples = {
      {"auto t = std::chrono::steady_clock::now();", true},
      {"const char* home = getenv(\"HOME\");", true},
      {"std::thread worker([] {});", true},
      {"std::mutex m;", true},
      {"pid_t p = fork();", true},
      {"std::ofstream out(path);", true},
      {"void* p = mmap(nullptr, n, 0, 0, fd, 0);", true},
      {"std::fgets(buffer, n, stdin);", true},
      {"std::cout << answer;", true},
      {"::read(STDIN_FILENO, p, n);", true},
      {"port::Stream& stdio_stream;", false},
      {"static int counter = 0;", true},
      {"static std::map<int, int> cache;", true},
      {"static constexpr int kLimit = 4;", false},
      {"static const char* names[] = {};", false},
      {"core::Mutex _mutex;", false},
      {"port::Clock& clock;", false},
      {"std::string environment_name;", false},
  };
  std::vector<std::regex> rules;
  for (const auto& rule : kRules) rules.emplace_back(rule.pattern, std::regex::ECMAScript);
  for (const auto& [line, forbidden] : samples) {
    bool hit = false;
    for (const auto& rule : rules) hit = hit || std::regex_search(line, rule);
    EXPECT_EQ(hit, forbidden) << line;
  }
  EXPECT_EQ(strip_comments_and_strings("a // fork()\nb /* mmap( */ c \"getenv\" R\"x(std::thread)x\" d"), "a \nb  c \"\" \"\" d");
}

}  // namespace
