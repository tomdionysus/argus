//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

// The composition root: the one place that names the concrete adapters, builds them and wires
// them into the components, and stops them in reverse order.

#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "argus/index/config.h"
#include "argus/index/file_set.h"
#include "argus/index/indexer.h"
#include "argus/index/locations.h"
#include "argus/index/root.h"
#include "argus/lang/parser.h"
#include "argus/mcp/call_log.h"
#include "argus/mcp/roots.h"
#include "argus/mcp/server.h"
#include "argus/mcp/status_line.h"
#include "argus/mcp/tools.h"
#include "argus/mcp/upgrade.h"
#include "argus/mcp/usage.h"
#include "argus/mcp/warmup.h"
#include "argus/query/brief.h"
#include "argus/query/find.h"
#include "argus/query/grep.h"
#include "argus/query/map.h"
#include "argus/query/refs.h"
#include "argus/query/show.h"
#include "argus/query/status.h"
#include "argus/setup/claude.h"
#include "argus/store/gc.h"
#include "argus/store/store.h"
#include "argus/system/system_files.h"
#include "argus/system/system_process.h"
#include "argus/system/system_runtime.h"
#include "argus/version.h"

namespace {

using namespace argus;
using namespace std::chrono_literals;

constexpr std::size_t kMaxConfig = 1 << 20;
constexpr std::size_t kOtherRoots = 4;  // the roots besides the session's a server keeps open
constexpr std::size_t kFoldAbove = 8;   // segments a store keeps before they are folded into one
constexpr std::int64_t kUnusedFor = 30 * 86400;
constexpr auto kStatusLineDeadline = std::chrono::seconds(1);  // seconds unused after which gc removes a store

// The adapters every command uses, built once, in dependency order.
struct World {
  system::SystemClock clock;
  system::SystemFiles files;
  system::SystemProcess process;
  system::SystemEnvironment environment;
  system::StderrLog log{port::Level::info};
  system::ThreadPool pool{std::max(1u, std::thread::hardware_concurrency()), 64};
};

// Reads the configuration; a missing file is an empty one.
std::optional<index::Config> load_config(World& world, const index::Locations& where, std::string& error) {
  std::optional<std::string> text;
  try {
    text = world.files.read(where.config, kMaxConfig);
  } catch (const std::exception& e) {
    error = "cannot read " + where.config + ": " + e.what();
    return std::nullopt;
  }
  auto config = index::parse_config(text.value_or(""), error);
  if (!config) error = where.config + ": " + error;
  return config;
}

// A root's store, brought up to date with the working tree before a command answers.
struct Refreshed {
  std::string root;
  std::optional<store::Store> store;
  index::IndexReport report;
  std::shared_ptr<const store::Snapshot> snapshot;
  bool session = true;  // the root holding the command's directory, not one it named
  std::string head;     // another root's HEAD, for the first line of its answers
};

// The where and the configuration every refresh reads; false, with the reason in error, if there is
// nowhere to keep an index or the configuration is wrong.
bool settings(World& world, std::optional<index::Locations>& where, std::optional<index::Config>& config, std::string& error) {
  where = index::locate(world.environment);
  if (!where) {
    error = "HOME is not set, so there is nowhere to keep the index";
    return false;
  }
  config = load_config(world, *where, error);
  return config.has_value();
}

// Brings out.root's store up to date with its tree.
void index_root(World& world, Refreshed& out, const index::Locations& where, const index::Config& config) {
  index::IndexOptions options;
  options.file_set.exclusions = config.exclusions_for(out.root);
  if (config.max_files) options.file_set.max_files = *config.max_files;

  out.store.emplace(world.files, store::store_directory(where.cache, out.root), out.root);
  index::FileSet file_set(world.files, world.process);
  std::vector<lang::Parser> parsers(world.pool.width());  // one for each worker
  index::Indexer indexer(
      world.files, file_set, *out.store, world.pool,
      [&parsers](std::size_t worker, core::Language l, std::string_view s) { return parsers[worker].parse(l, s); }, port::Logger(world.log, "index"));
  out.report = indexer.refresh(out.root, options);
  out.snapshot = out.store->snapshot();
  out.store->note_use(world.clock.wall_seconds());
}

// Refreshes the store of the root the command runs in, or of the one it names (a path, or a tree
// by name); false, with the reason in error, if there is nowhere to keep it, the configuration is
// wrong, or the root named may not be searched.
bool refresh(World& world, Refreshed& out, std::string_view named, std::string& error) {
  std::optional<index::Locations> where;
  std::optional<index::Config> config;
  if (!settings(world, where, config, error)) return false;
  const std::string cwd = world.environment.current_directory();
  const std::string own = index::find_root(world.files, cwd);
  out.root = own;
  out.session = true;
  if (!named.empty()) {
    const auto chosen = index::resolve_root(world.files, world.process, *config, cwd, own, named, error);
    if (!chosen) return false;
    if (*chosen != world.files.real_path(own).value_or(own)) {
      out.root = *chosen;
      out.session = false;
      out.head = index::read_head(world.files, out.root);
    }
  }
  index_root(world, out, *where, *config);
  return true;
}

// Refreshes the store of a root already resolved, not the session's.
bool refresh_other(World& world, Refreshed& out, const std::string& root, std::string& error) {
  std::optional<index::Locations> where;
  std::optional<index::Config> config;
  if (!settings(world, where, config, error)) return false;
  out.root = root;
  out.session = false;
  out.head = index::read_head(world.files, root);
  index_root(world, out, *where, *config);
  return true;
}

bool refresh(World& world, Refreshed& out, std::string& error) { return refresh(world, out, {}, error); }

// As refresh, saying why on stderr: the command line's form.
bool refresh(World& world, Refreshed& out, std::string_view named = {}) {
  std::string error;
  if (refresh(world, out, named, error)) return true;
  std::fprintf(stderr, "argus: %s\n", error.c_str());
  return false;
}

// Where a command's paths are taken from: its directory, or the top of the root it named.
std::string base_of(World& world, const Refreshed& r) { return r.session ? world.environment.current_directory() : r.root; }

// An answer from a root the command named says first which, and at what HEAD.
std::string heading(const Refreshed& r) { return r.session ? "" : "root " + r.root + (r.head.empty() ? "" : " at " + r.head) + "\n"; }

void print(const std::string& text) {
  std::fwrite(text.data(), 1, text.size(), stdout);
  std::fflush(stdout);
}

// Folding comes after the answer, so that no answer waits on it.
void fold(World& world, store::Store& store) {
  if (store.compact(kFoldAbove, 1s) == store::Outcome::busy) port::Logger(world.log, "store").info("another process holds the lock; not folded");
}

// `--background`: the warm-up a running server asks of a new binary, at a lower priority than the
// sessions it serves.
int status_command(World& world, const std::vector<std::string_view>& args) {
  for (const auto a : args) {
    if (a != "--background") {
      std::fprintf(stderr, "argus index: unknown option %.*s\n", static_cast<int>(a.size()), a.data());
      return 2;
    }
    setpriority(PRIO_PROCESS, 0, 10);
  }
  Refreshed r;
  if (!refresh(world, r)) return 1;
  print(query::status({r.root, r.store->directory(), r.snapshot.get(), &r.report}));
  fold(world, *r.store);
  return r.report.ok ? 0 : 1;
}

constexpr const char* kGrepUsage =
    "usage: argus grep [options] <pattern> [path...]\n"
    "\n"
    "  -i             ignore ASCII case\n"
    "  -F, --literal  the pattern is a string, not a regular expression\n"
    "  -C, --context <n>\n"
    "                 show n lines of context around each match\n"
    "  -A, -B <n>     show n lines after (-A) or before (-B) each match, in place of -C on that side\n"
    "  -n             accepted and ignored: every line is numbered\n"
    "  --path <path>  only under this path or glob, as a path after the pattern; may be repeated\n"
    "  --lang <name>  only files of this language (c, cpp, javascript, typescript, tsx, rust,\n"
    "                 python, shell, markdown, cmake, yaml); may be repeated\n"
    "  --budget <n>   the answer's size in tokens (default 800)\n"
    "\n"
    "Paths and globs (* and ? within a directory, ** across) narrow the search; with none, it\n"
    "covers the directory the command runs in.\n";

bool number(std::string_view text, std::size_t& out) {
  if (text.empty() || text.size() > 9 || text.find_first_not_of("0123456789") != std::string_view::npos) return false;
  out = std::stoul(std::string(text));
  return true;
}

int grep_command(World& world, const std::vector<std::string_view>& args, std::string_view named_root, mcp::CallEntry& call) {
  query::GrepRequest request;
  std::vector<std::string_view> positional;
  std::vector<std::string_view> named_paths;
  bool options = true;
  const auto usage = [](const char* problem) {
    std::fprintf(stderr, "argus grep: %s\n%s", problem, kGrepUsage);
    return 2;
  };
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string_view a = args[i];
    const bool has_value = i + 1 < args.size();
    if (!options || a.empty() || a[0] != '-' || a == "-") {
      positional.push_back(a);
    } else if (a == "--") {
      options = false;
    } else if (a == "-h" || a == "--help") {
      std::fputs(kGrepUsage, stdout);
      return 0;
    } else if (a == "-i") {
      request.ignore_case = true;
    } else if (a == "-F" || a == "--literal") {
      request.literal = true;
    } else if (a == "-n") {
      // grep's habit; every line is numbered already.
    } else if (a == "--path") {
      if (!has_value) return usage("--path takes a path");
      named_paths.push_back(args[++i]);
    } else if ((a.starts_with("-C") || a.starts_with("-A") || a.starts_with("-B")) && a.size() > 2) {
      std::size_t n = 0;
      if (!number(a.substr(2), n)) return usage("-C, -A and -B take a number of lines");
      (a[1] == 'C' ? request.context : a[1] == 'A' ? request.after.emplace() : request.before.emplace()) = n;
    } else if (a == "-C" || a == "--context" || a == "-A" || a == "-B") {
      std::size_t n = 0;
      if (!has_value || !number(args[++i], n)) return usage("-C, --context, -A and -B take a number of lines");
      (a == "-C" || a == "--context" ? request.context : a == "-A" ? request.after.emplace() : request.before.emplace()) = n;
    } else if (a == "--budget") {
      if (!has_value || !number(args[++i], request.budget)) return usage("--budget takes a number of tokens");
    } else if (a == "--lang") {
      if (!has_value) return usage("--lang takes a language");
      const core::Language language = core::language_from_name(args[++i]);
      if (language == core::Language::none) return usage("unknown language");
      request.languages.push_back(language);
    } else {
      return usage("unknown option");
    }
  }
  if (positional.empty()) return usage("no pattern");
  request.pattern = std::string(positional[0]);

  Refreshed r;
  call.exit = 1;
  if (!refresh(world, r, named_root)) return 2;
  call.root = r.root;
  const std::string cwd = base_of(world, r);
  std::vector<std::string_view> paths(positional.begin() + 1, positional.end());
  paths.insert(paths.end(), named_paths.begin(), named_paths.end());
  if (paths.empty()) paths.push_back(".");
  for (const auto p : paths) {
    const auto filter = query::relative_filter(r.root, cwd, p);
    if (!filter) {
      std::fprintf(stderr, "argus grep: %.*s is outside %s\n", static_cast<int>(p.size()), p.data(), r.root.c_str());
      return 2;
    }
    if (filter->empty()) {
      request.paths.clear();  // the whole root
      break;
    }
    request.paths.push_back(*filter);
  }
  if (!r.report.ok) std::fprintf(stderr, "argus: the index could not be refreshed (%s); answering from it as it stands\n", r.report.error.c_str());
  const auto outcome = query::grep(world.files, r.root, *r.snapshot, request);
  if (!outcome.ok) {
    std::fprintf(stderr, "argus grep: %s\n", outcome.error.c_str());
    return 2;
  }
  print(heading(r) + outcome.text);
  call.exit = 0;
  call.bytes = outcome.text.size();
  call.marks = mcp::marks_of(outcome) | (r.report.ok ? 0u : unsigned{mcp::mark_stale});
  fold(world, *r.store);
  return 0;
}

constexpr const char* kMapUsage =
    "usage: argus map [options] [file | directory]\n"
    "\n"
    "  --budget <n>   the answer's size in tokens (default 800)\n"
    "\n"
    "A file's outline: its definitions with their line spans and signatures. A directory's tree:\n"
    "its subdirectories and files with their principal symbols. With no path, the directory the\n"
    "command runs in; at the root, the project.\n";

int map_command(World& world, const std::vector<std::string_view>& args, std::string_view named_root, mcp::CallEntry& call) {
  query::MapRequest request;
  std::vector<std::string_view> positional;
  const auto usage = [](const char* problem) {
    std::fprintf(stderr, "argus map: %s\n%s", problem, kMapUsage);
    return 2;
  };
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string_view a = args[i];
    if (a == "-h" || a == "--help") {
      std::fputs(kMapUsage, stdout);
      return 0;
    } else if (a == "--budget") {
      if (i + 1 >= args.size() || !number(args[++i], request.budget)) return usage("--budget takes a number of tokens");
    } else if (a.size() > 1 && a[0] == '-') {
      return usage("unknown option");
    } else {
      positional.push_back(a);
    }
  }
  if (positional.size() > 1) return usage("name one file or directory");

  Refreshed r;
  call.exit = 1;
  if (!refresh(world, r, named_root)) return 2;
  call.root = r.root;
  const std::string_view given = positional.empty() ? std::string_view(".") : positional[0];
  const auto path = query::relative_filter(r.root, base_of(world, r), given);
  if (!path) {
    std::fprintf(stderr, "argus map: %.*s is outside %s\n", static_cast<int>(given.size()), given.data(), r.root.c_str());
    return 2;
  }
  request.path = *path;
  if (!r.report.ok) std::fprintf(stderr, "argus: the index could not be refreshed (%s); answering from it as it stands\n", r.report.error.c_str());
  const auto outcome = query::map(world.files, r.root, *r.snapshot, request);
  if (!outcome.ok) {
    std::fprintf(stderr, "argus map: %s\n", outcome.error.c_str());
    return 2;
  }
  print(heading(r) + outcome.text);
  call.exit = 0;
  call.bytes = outcome.text.size();
  call.marks = mcp::marks_of(outcome) | (r.report.ok ? 0u : unsigned{mcp::mark_stale});
  fold(world, *r.store);
  return 0;
}

constexpr const char* kFindUsage =
    "usage: argus find [options] <name>\n"
    "       argus find [options] --about <words>\n"
    "       argus find --kind <kind> | --path <path> [options]\n"
    "\n"
    "  --about <words>  rank definitions by these words, in their names, comments and bodies\n"
    "  --kind <kind>  only definitions of this kind (function, method, class, struct, ...); may be repeated\n"
    "  --lang <name>  only files of this language; may be repeated\n"
    "  --path <path>  only under this path or glob; may be repeated\n"
    "  --budget <n>   the answer's size in tokens (default 800)\n"
    "\n"
    "Whole names first, ignoring case; then names beginning with it; then close matches.\n"
    "name* asks for the beginning; Scope::name or a.b narrows by the qualified name. Files\n"
    "named so follow the definitions. A name of several words, or one that finds nothing,\n"
    "is taken as words. With no name and no words, find lists the definitions of a kind or\n"
    "under a path.\n";

int find_command(World& world, const std::vector<std::string_view>& args, std::string_view named_root, mcp::CallEntry& call) {
  query::FindRequest request;
  std::vector<std::string_view> positional;
  std::vector<std::string_view> paths;
  const auto usage = [](const char* problem) {
    std::fprintf(stderr, "argus find: %s\n%s", problem, kFindUsage);
    return 2;
  };
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string_view a = args[i];
    const bool has_value = i + 1 < args.size();
    if (a == "-h" || a == "--help") {
      std::fputs(kFindUsage, stdout);
      return 0;
    } else if (a == "--budget") {
      if (!has_value || !number(args[++i], request.budget)) return usage("--budget takes a number of tokens");
    } else if (a == "--about") {
      if (!has_value) return usage("--about takes words");
      request.about = std::string(args[++i]);
    } else if (a == "--kind") {
      core::SymbolKind kind{};
      if (!has_value || !core::symbol_kind_from_name(args[++i], kind)) return usage("unknown kind");
      request.kinds.push_back(kind);
    } else if (a == "--lang") {
      if (!has_value) return usage("--lang takes a language");
      const core::Language language = core::language_from_name(args[++i]);
      if (language == core::Language::none) return usage("unknown language");
      request.languages.push_back(language);
    } else if (a == "--path") {
      if (!has_value) return usage("--path takes a path");
      paths.push_back(args[++i]);
    } else if (a.size() > 1 && a[0] == '-') {
      return usage("unknown option");
    } else {
      positional.push_back(a);
    }
  }
  if (positional.size() > 1 || (positional.size() == 1 && !request.about.empty())) return usage("name one thing to find, or give words with --about");
  if (positional.size() == 1) request.name = std::string(positional[0]);

  Refreshed r;
  call.exit = 1;
  if (!refresh(world, r, named_root)) return 2;
  call.root = r.root;
  const std::string cwd = base_of(world, r);
  for (const auto p : paths) {
    const auto filter = query::relative_filter(r.root, cwd, p);
    if (!filter) {
      std::fprintf(stderr, "argus find: %.*s is outside %s\n", static_cast<int>(p.size()), p.data(), r.root.c_str());
      return 2;
    }
    if (filter->empty()) {
      request.paths.clear();
      break;
    }
    request.paths.push_back(*filter);
  }
  if (!r.report.ok) std::fprintf(stderr, "argus: the index could not be refreshed (%s); answering from it as it stands\n", r.report.error.c_str());
  const auto outcome = query::find(*r.snapshot, request);
  if (!outcome.ok) {
    std::fprintf(stderr, "argus find: %s\n", outcome.error.c_str());
    return 2;
  }
  print(heading(r) + outcome.text);
  call.exit = 0;
  call.bytes = outcome.text.size();
  call.marks = mcp::marks_of(outcome) | (r.report.ok ? 0u : unsigned{mcp::mark_stale});
  fold(world, *r.store);
  return 0;
}

constexpr const char* kShowUsage =
    "usage: argus show [options] <name | path:line | path:first-last>\n"
    "\n"
    "  --path <path>  only definitions under this path or glob; may be repeated\n"
    "  --budget <n>   the answer's size in tokens (default 800)\n"
    "\n"
    "A name shows the source of each definition of it, with the comments above, bodies first.\n"
    "A line span shows those lines and names the definition that holds them.\n";

int show_command(World& world, const std::vector<std::string_view>& args, std::string_view named_root, mcp::CallEntry& call) {
  query::ShowRequest request;
  std::vector<std::string_view> positional;
  std::vector<std::string_view> paths;
  const auto usage = [](const char* problem) {
    std::fprintf(stderr, "argus show: %s\n%s", problem, kShowUsage);
    return 2;
  };
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string_view a = args[i];
    const bool has_value = i + 1 < args.size();
    if (a == "-h" || a == "--help") {
      std::fputs(kShowUsage, stdout);
      return 0;
    } else if (a == "--budget") {
      if (!has_value || !number(args[++i], request.budget)) return usage("--budget takes a number of tokens");
    } else if (a == "--path") {
      if (!has_value) return usage("--path takes a path");
      paths.push_back(args[++i]);
    } else if (a.size() > 1 && a[0] == '-') {
      return usage("unknown option");
    } else {
      positional.push_back(a);
    }
  }
  if (positional.size() != 1) return usage("name one definition or one line span");
  request.target = std::string(positional[0]);

  Refreshed r;
  call.exit = 1;
  if (!refresh(world, r, named_root)) return 2;
  call.root = r.root;
  const std::string cwd = base_of(world, r);
  const auto outside = [&](std::string_view p) {
    std::fprintf(stderr, "argus show: %.*s is outside %s\n", static_cast<int>(p.size()), p.data(), r.root.c_str());
    return 2;
  };
  // A span's path, like a filter, is given from where the command runs.
  if (auto span = query::parse_span(request.target)) {
    const auto relative = query::relative_filter(r.root, cwd, span->path);
    if (!relative || relative->empty()) return outside(span->path);
    request.target = *relative + request.target.substr(span->path.size());
  }
  for (const auto p : paths) {
    const auto filter = query::relative_filter(r.root, cwd, p);
    if (!filter) return outside(p);
    if (filter->empty()) {
      request.paths.clear();
      break;
    }
    request.paths.push_back(*filter);
  }
  if (!r.report.ok) std::fprintf(stderr, "argus: the index could not be refreshed (%s); answering from it as it stands\n", r.report.error.c_str());
  const auto outcome = query::show(world.files, r.root, *r.snapshot, request);
  if (!outcome.ok) {
    std::fprintf(stderr, "argus show: %s\n", outcome.error.c_str());
    return 2;
  }
  print(heading(r) + outcome.text);
  call.exit = 0;
  call.bytes = outcome.text.size();
  call.marks = mcp::marks_of(outcome) | (r.report.ok ? 0u : unsigned{mcp::mark_stale});
  fold(world, *r.store);
  return 0;
}

constexpr const char* kRefsUsage =
    "usage: argus refs [uses | callers | callees | implementations] [options] <name>\n"
    "       argus refs includes [options] <path>\n"
    "\n"
    "  uses             every use (the default)\n"
    "  callers          only the calls\n"
    "  callees          what the name's definitions call, each with the definition the call is of\n"
    "  implementations  the types naming it as a base, or as an interface or trait they implement\n"
    "  includes         the files whose includes or imports resolve to the path\n"
    "  --kind <kind>    the kind, as the MCP tool names it, in place of the leading word\n"
    "  --path <path>    only uses (or definitions, types, including files) under this path or glob;\n"
    "                   may be repeated\n"
    "  --budget <n>     the answer's size in tokens (default 800)\n"
    "\n"
    "The uses of a name in the structured languages, by file, each labelled with the definition it\n"
    "is in. Each use is judged against the definitions the name gives (Session::open narrows them)\n"
    "by the text alone: its receiver's declared type, its qualifier, where it stands and what its\n"
    "file includes. The answer lists the uses resolved to the target, then those through a base\n"
    "type, then those matched by name only, and counts the uses of other definitions it left out.\n"
    "An include or import is resolved by path, as the language looks for it, without a build's\n"
    "include paths or a package manager's.\n";

int refs_command(World& world, const std::vector<std::string_view>& args, std::string_view named_root, mcp::CallEntry& call) {
  query::RefsRequest request;
  std::vector<std::string_view> positional;
  std::vector<std::string_view> paths;
  std::optional<std::string_view> kind_given;
  const auto usage = [](const char* problem) {
    std::fprintf(stderr, "argus refs: %s\n%s", problem, kRefsUsage);
    return 2;
  };
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string_view a = args[i];
    const bool has_value = i + 1 < args.size();
    if (a == "-h" || a == "--help") {
      std::fputs(kRefsUsage, stdout);
      return 0;
    } else if (a == "--budget") {
      if (!has_value || !number(args[++i], request.budget)) return usage("--budget takes a number of tokens");
    } else if (a == "--path") {
      if (!has_value) return usage("--path takes a path");
      paths.push_back(args[++i]);
    } else if (a == "--kind") {
      if (!has_value || kind_given) return usage("--kind takes one kind of reference");
      kind_given = args[++i];
    } else if (a.size() > 1 && a[0] == '-') {
      return usage("unknown option");
    } else {
      positional.push_back(a);
    }
  }
  if (positional.size() == 2 && kind_given) return usage("give the kind once, as a word or with --kind");
  if (positional.size() == 2 || kind_given) {
    const std::string_view kind = kind_given ? *kind_given : positional[0];
    if (kind == "uses") {
      request.kind = query::RefsKind::uses;
    } else if (kind == "callers") {
      request.kind = query::RefsKind::callers;
    } else if (kind == "callees") {
      request.kind = query::RefsKind::callees;
    } else if (kind == "implementations") {
      request.kind = query::RefsKind::implementations;
    } else if (kind == "includes") {
      request.kind = query::RefsKind::includes;
    } else {
      return usage("the kind of reference is uses, callers, callees, implementations or includes");
    }
    if (!kind_given) positional.erase(positional.begin());
  }
  if (positional.size() != 1) return usage(positional.empty() ? "name one thing" : "name one thing; narrow by path with --path");
  request.target = std::string(positional[0]);

  Refreshed r;
  call.exit = 1;
  if (!refresh(world, r, named_root)) return 2;
  call.root = r.root;
  const std::string cwd = base_of(world, r);
  for (const auto p : paths) {
    const auto filter = query::relative_filter(r.root, cwd, p);
    if (!filter) {
      std::fprintf(stderr, "argus refs: %.*s is outside %s\n", static_cast<int>(p.size()), p.data(), r.root.c_str());
      return 2;
    }
    if (filter->empty()) {
      request.paths.clear();
      break;
    }
    request.paths.push_back(*filter);
  }
  if (request.kind == query::RefsKind::includes) {
    // The path, like a filter, is given from where the command runs.
    const auto relative = query::relative_filter(r.root, cwd, request.target);
    if (!relative || relative->empty()) {
      std::fprintf(stderr, "argus refs: %s is outside %s\n", request.target.c_str(), r.root.c_str());
      return 2;
    }
    request.target = *relative;
  }
  if (!r.report.ok) std::fprintf(stderr, "argus: the index could not be refreshed (%s); answering from it as it stands\n", r.report.error.c_str());
  const auto outcome = query::refs(world.files, r.root, *r.snapshot, request);
  if (!outcome.ok) {
    std::fprintf(stderr, "argus refs: %s\n", outcome.error.c_str());
    return 2;
  }
  print(heading(r) + outcome.text);
  call.exit = 0;
  call.bytes = outcome.text.size();
  call.marks = mcp::marks_of(outcome) | (r.report.ok ? 0u : unsigned{mcp::mark_stale});
  fold(world, *r.store);
  return 0;
}

std::string size_text(std::uint64_t bytes) {
  char out[32];
  if (bytes < 1024 * 1024) {
    std::snprintf(out, sizeof out, "%.1f KB", static_cast<double>(bytes) / 1024);
  } else {
    std::snprintf(out, sizeof out, "%.1f MB", static_cast<double>(bytes) / (1024 * 1024));
  }
  return out;
}

int gc_command(World& world, const std::vector<std::string_view>& args) {
  store::GcRequest request{world.clock.wall_seconds(), kUnusedFor, {}};
  for (const auto arg : args) {
    if (arg.empty() || arg.front() == '-') {
      std::fputs(
          "usage: argus gc [root...]\n\nRemoves the indexes of roots that no longer exist, that have not been used for 30 days, or that a\n"
          "writer left half-written. Given roots, removes their indexes and no others.\n",
          stderr);
      return 2;
    }
    std::string root = arg.front() == '/' ? std::string(arg) : world.environment.current_directory() + "/" + std::string(arg);
    while (root.size() > 1 && root.back() == '/') root.pop_back();
    request.roots.push_back(std::move(root));
  }
  const auto where = index::locate(world.environment);
  if (!where) {
    std::fputs("argus: HOME is not set, so there is no index to collect\n", stderr);
    return 1;
  }
  const auto report = store::collect_garbage(world.files, where->cache, request, 1s);
  std::uint64_t freed = 0;
  for (const auto& r : report.removed) freed += r.bytes;
  std::string text = report.removed.empty()
                         ? "nothing to remove"
                         : "removed " + std::to_string(report.removed.size()) + (report.removed.size() == 1 ? " index, " : " indexes, ") + size_text(freed);
  text += "; " + std::to_string(report.kept) + " kept";
  if (!report.busy.empty()) text += ", " + std::to_string(report.busy.size()) + " in use and left";
  if (!report.unknown.empty()) text += ", " + std::to_string(report.unknown.size()) + " named with no index";
  text += "\n";
  for (const auto& r : report.removed) text += "  " + r.directory + "  " + (r.root.empty() ? std::string("-") : r.root) + ": " + r.reason + "\n";
  for (const auto& b : report.busy) text += "  " + b + ": in use\n";
  for (const auto& u : report.unknown) text += "  " + u + ": no index\n";
  for (const auto& f : report.formats) text += "  " + f + ": an older format's directory, empty\n";
  print(text);
  return 0;
}

// One session's MCP server on stdin and stdout. Each call refreshes the index first; the store is
// folded once the answer has gone. Between answers it moves to a new binary installed over its own
// (the design: "A running server upgrades itself"); `--resume <state>` is how that binary starts.
int mcp_command(World& world, const std::vector<std::string_view>& args) {
  const bool resumed = args.size() == 3 && args[1] == "--resume";
  if (args.size() != 1 && !resumed) {
    std::fputs("usage: argus mcp\n\nServes the tools over MCP on stdin and stdout, for one session.\n", stderr);
    return 2;
  }
  mcp::Json state;
  if (resumed) {
    std::string error;
    if (auto parsed = mcp::parse_json(args[2], error)) {
      state = std::move(*parsed);
    } else {
      port::Logger(world.log, "mcp").warning("cannot read the state resumed from: " + error);
    }
  }
  system::StdioStream stream(STDIN_FILENO, STDOUT_FILENO);
  std::optional<mcp::SessionLog> session;  // none without HOME: there is nowhere to keep it
  if (const auto where = index::locate(world.environment)) {
    const std::string root = index::find_root(world.files, world.environment.current_directory());
    const auto parent = world.environment.ancestors(1);
    session.emplace(world.files, world.clock, store::store_directory(where->cache, root), world.environment.process_id(), parent.empty() ? 0 : parent[0],
                    resumed);
  }
  // `last` is the serving thread's alone; the startup refresh keeps its own, and folds it before
  // any call may refresh.
  std::optional<Refreshed> last;
  mcp::Warmup warmup(
      [&world, &last](std::string& error) -> std::optional<mcp::Indexed> {
        last.emplace();
        if (!refresh(world, *last, error)) {
          last.reset();
          return std::nullopt;
        }
        return mcp::Indexed{last->root, last->snapshot, last->report.ok ? "" : last->report.error, "", true};
      },
      port::Logger(world.log, "index"));
  const std::string cwd = world.environment.current_directory();
  const std::string root = index::find_root(world.files, cwd);
  // The other roots a call names, the serving thread's alone; each is refreshed on its call.
  mcp::Roots others(
      [&world](const std::string& other) {
        auto held = std::make_shared<Refreshed>();
        return mcp::Roots::Root{[&world, held, other](std::string& error) -> std::optional<mcp::Indexed> {
                                  if (!refresh_other(world, *held, other, error)) return std::nullopt;
                                  return mcp::Indexed{held->root, held->snapshot, held->report.ok ? "" : held->report.error, held->head, held->session};
                                },
                                [&world, held] {
                                  if (held->store) fold(world, *held->store);
                                },
                                [&world, held] {
                                  if (held->store) fold(world, *held->store);
                                  held->snapshot.reset();
                                  held->store.reset();
                                }};
      },
      kOtherRoots);
  mcp::Tools tools(world.files, cwd, [&](std::string_view named, std::string& error) -> std::optional<mcp::Indexed> {
    if (named.empty()) return warmup.refresh(error);
    const auto where = index::locate(world.environment);
    if (!where) {
      error = "HOME is not set, so there is nowhere to keep the index";
      return std::nullopt;
    }
    const auto config = load_config(world, *where, error);
    if (!config) return std::nullopt;
    const auto chosen = index::resolve_root(world.files, world.process, *config, cwd, root, named, error);
    if (!chosen) return std::nullopt;
    if (*chosen == world.files.real_path(root).value_or(root)) return warmup.refresh(error);
    return others.refresh(*chosen, error);
  });
  // The call is logged once its answer has gone; `pending` is the serving thread's alone.
  std::optional<mcp::CallLog> calls;
  if (const auto where = index::locate(world.environment)) calls.emplace(world.files, world.clock, where->cache + "/" + std::string(mcp::calls_directory));
  const std::string session_id = world.environment.variable("CLAUDE_CODE_SESSION_ID").value_or("");
  std::optional<mcp::CallEntry> pending;
  // The check of a new binary runs on a thread of its own, never the indexer's workers; it is
  // stopped before the Upgrade that posts to it goes.
  system::ThreadPool checks{1, 1};
  const auto cache = index::locate(world.environment);
  mcp::Upgrade upgrade(world.files, world.process, checks, port::Logger(world.log, "mcp"), world.environment.executable().value_or(""), version, root,
                       cache ? cache->cache : std::string());
  mcp::Server server(
      mcp::tool_list(),
      [&](const std::string& name, const mcp::Json& arguments) {
        const auto began = world.clock.steady();
        auto answer = tools.call(name, arguments);
        // An answer from a binary about to be replaced says so, and which versions.
        if (answer.result) answer.result->text.insert(0, upgrade.stale_note());
        if (session) session->count();
        mcp::CallEntry& entry = pending.emplace();
        entry.wall = world.clock.wall_seconds();
        entry.session = session_id;
        entry.via = "mcp";
        entry.root = answer.result && !answer.result->root.empty() ? answer.result->root : root;
        entry.tool = name;
        entry.ms = std::chrono::duration_cast<std::chrono::milliseconds>(world.clock.steady() - began).count();
        entry.bytes = answer.result ? answer.result->text.size() : answer.refused.size();
        entry.exit = !answer.result ? 2 : answer.result->error ? 1 : 0;
        entry.marks = answer.result ? answer.result->marks : 0u;
        entry.arguments = arguments;
        return answer;
      },
      version);
  if (resumed) server.resume(state);
  warmup.begin();
  std::thread startup([&world, &warmup] {
    warmup.run([&world](std::string& error) -> std::optional<mcp::Indexed> {
      Refreshed own;
      if (!refresh(world, own, error)) return std::nullopt;
      fold(world, *own.store);
      if (!own.report.ok) error = own.report.error;
      return own.report.ok ? std::optional<mcp::Indexed>(mcp::Indexed{own.root, own.snapshot, "", "", true}) : std::nullopt;
    });
  });
  server.serve(
      stream,
      [&] {
        if (pending && calls) calls->record(*pending);
        pending.reset();
        if (last) fold(world, *last->store);
        others.after_answer();
        upgrade.after_answer(!stream.waiting() && !warmup.running(), mcp::write_json(server.state()));
      },
      // Between messages, so that an install is taken up at the next quiet moment, not on a call.
      [&] { upgrade.after_answer(!warmup.running(), mcp::write_json(server.state())); });
  checks.stop();
  startup.join();  // a session that ends at once still lets its first refresh finish its write
  if (session) session->end();
  return 0;
}

// The status line Claude Code runs after each event: it reads the session's context as JSON on
// stdin, and opens no index for writing and refreshes nothing, so that it stays cheap. The whole run,
// stdin included, has a deadline: a status line that hangs would pile up processes.
int statusline_command(World& world) {
  std::thread([] {
    std::this_thread::sleep_for(kStatusLineDeadline);
    constexpr std::string_view kTimedOut = "argus: status line timed out";
    [[maybe_unused]] const auto put = ::write(STDOUT_FILENO, kTimedOut.data(), kTimedOut.size());
    std::_Exit(0);
  }).detach();
  constexpr std::size_t kMaxInput = 1 << 20;
  system::StdioStream stream(STDIN_FILENO, STDOUT_FILENO);
  std::string input;
  for (;;) {
    std::string line;
    const auto read = stream.read_line(kMaxInput, line);
    if (read != port::Stream::Read::line || input.size() + line.size() > kMaxInput) break;
    input += line;
    input += '\n';
  }
  const auto where = index::locate(world.environment);
  print(mcp::run_status_line(world.files, world.clock, input, where ? where->cache : std::string(), world.environment.ancestors(16)));
  return 0;
}

constexpr const char* kBriefUsage =
    "usage: argus brief [options] <name>\n"
    "\n"
    "  --path <path>    only definitions under this path or glob; may be repeated\n"
    "  --budget <n>     the answer's size in tokens (default 800)\n"
    "\n"
    "What to know before changing a definition, in one answer: where it is, its signature and the\n"
    "comment above it, who calls it, what it calls, what it overrides and what overrides it, and\n"
    "the tests that call it. A type is given where it is used and what implements it. The calls\n"
    "are judged as refs judges them: those resolved to the definition are listed, a file a line,\n"
    "under the definitions they are in; those through a base type or matched by name only are\n"
    "counted. A name with several definitions lists them; Session::open or --path narrows it.\n";

int brief_command(World& world, const std::vector<std::string_view>& args, std::string_view named_root, mcp::CallEntry& call) {
  query::BriefRequest request;
  std::vector<std::string_view> positional;
  std::vector<std::string_view> paths;
  const auto usage = [](const char* problem) {
    std::fprintf(stderr, "argus brief: %s\n%s", problem, kBriefUsage);
    return 2;
  };
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string_view a = args[i];
    const bool has_value = i + 1 < args.size();
    if (a == "-h" || a == "--help") {
      std::fputs(kBriefUsage, stdout);
      return 0;
    } else if (a == "--budget") {
      if (!has_value || !number(args[++i], request.budget)) return usage("--budget takes a number of tokens");
    } else if (a == "--path") {
      if (!has_value) return usage("--path takes a path");
      paths.push_back(args[++i]);
    } else if (a.size() > 1 && a[0] == '-') {
      return usage("unknown option");
    } else {
      positional.push_back(a);
    }
  }
  if (positional.size() != 1) return usage(positional.empty() ? "name one thing" : "name one thing; narrow by path with --path");
  request.name = std::string(positional[0]);

  Refreshed r;
  call.exit = 1;
  if (!refresh(world, r, named_root)) return 2;
  call.root = r.root;
  const std::string cwd = base_of(world, r);
  for (const auto p : paths) {
    const auto filter = query::relative_filter(r.root, cwd, p);
    if (!filter) {
      std::fprintf(stderr, "argus brief: %.*s is outside %s\n", static_cast<int>(p.size()), p.data(), r.root.c_str());
      return 2;
    }
    if (filter->empty()) {
      request.paths.clear();
      break;
    }
    request.paths.push_back(*filter);
  }
  if (!r.report.ok) std::fprintf(stderr, "argus: the index could not be refreshed (%s); answering from it as it stands\n", r.report.error.c_str());
  const auto outcome = query::brief(world.files, r.root, *r.snapshot, request);
  if (!outcome.ok) {
    std::fprintf(stderr, "argus brief: %s\n", outcome.error.c_str());
    return 2;
  }
  print(heading(r) + outcome.text);
  call.exit = 0;
  call.bytes = outcome.text.size();
  call.marks = mcp::marks_of(outcome) | (r.report.ok ? 0u : unsigned{mcp::mark_stale});
  fold(world, *r.store);
  return 0;
}

int setup_command(World& world, const std::vector<std::string_view>& args) {
  const bool remove = args.size() == 2 && args[1] == "--remove";
  if (args.empty() || args[0] != "claude" || (args.size() == 2 && !remove) || args.size() > 2) {
    std::fputs(
        "usage: argus setup claude [--remove]\n\nRegisters this binary with Claude Code as the argus MCP server, at user scope with alwaysLoad,\n"
        "allows its tools in Claude Code's user settings without a prompt, sets its status line there\n"
        "unless another is set, and writes the /argus slash command. --remove undoes all of it.\n",
        stderr);
    return 2;
  }
  const auto executable = world.environment.executable();
  const auto settings = setup::claude_settings_path(world.environment);
  if (!executable || !settings) {
    std::fputs(!executable ? "argus: cannot tell where this binary is\n" : "argus: HOME is not set, so there are no Claude Code settings\n", stderr);
    return 1;
  }
  const auto report = setup::setup_claude(world.process, world.files, {*executable, *settings, world.environment.current_directory(), remove});
  for (const auto& line : report.lines) std::fprintf(report.ok ? stdout : stderr, "%s\n", line.c_str());
  return report.ok ? 0 : 1;
}

constexpr const char* kUsage =
    "Argus - The Code Map\n"
    "\n"
    "usage: argus <command> [arguments]\n"
    "\n"
    "  mcp            serve the tools over MCP on stdio\n"
    "  map [path]     the outline of a project, directory or file\n"
    "  find <name>    where a name is defined; --about <words> ranks by words\n"
    "  show <name>    the source of a definition\n"
    "  brief <name>   a definition's signature, callers, callees, overrides and tests, in one answer\n"
    "  refs <name>    where a name is used, or only called\n"
    "  grep <regex>   full-text search over every text file\n"
    "  history <x>    commits and blame for a path or symbol (planned, not yet built)\n"
    "  index          build the index of this project, or bring it up to date, and say what it holds\n"
    "  status         index, by its older name\n"
    "  gc [root...]   remove indexes of roots gone or unused, or of the roots named\n"
    "  statusline     a status line for Claude Code: the index and the session's calls\n"
    "  setup claude   register with Claude Code: the tools, the status line, /argus; --remove undoes it\n"
    "\n"
    "  --version      print the version\n"
    "\n"
    "map, find, show, brief, refs and grep take --root <path | tree>: answer from another tree, a\n"
    "path or a name from config.yaml's trees, inside the project or a prefix of its allow:. Paths\n"
    "are then from that tree's top.\n";

}  // namespace

int main(int argc, char** argv) {
  const std::vector<std::string_view> args(argv + 1, argv + argc);
  if (args.empty() || args[0] == "--help" || args[0] == "-h" || args[0] == "help") {
    std::fputs(kUsage, args.empty() ? stderr : stdout);
    return args.empty() ? 2 : 0;
  }
  if (args[0] == "--version" || args[0] == "version") {
    std::printf("argus %s\n", argus::version);
    return 0;
  }
  World world;
  if (args[0] == "mcp") return mcp_command(world, args);
  if (args[0] == "statusline") return statusline_command(world);
  if (args[0] == "index" || args[0] == "status") return status_command(world, std::vector<std::string_view>(args.begin() + 1, args.end()));
  using Verb = int (*)(World&, const std::vector<std::string_view>&, std::string_view, mcp::CallEntry&);
  const std::pair<std::string_view, Verb> verbs[] = {{"grep", grep_command}, {"map", map_command},     {"find", find_command},
                                                     {"show", show_command}, {"brief", brief_command}, {"refs", refs_command}};
  for (const auto& [verb, run] : verbs) {
    if (args[0] != verb) continue;
    const std::vector<std::string_view> words(args.begin() + 1, args.end());
    mcp::CallEntry call;
    call.exit = 2;
    const auto began = world.clock.steady();
    // --root is every verb's, so it is taken here, before the verb reads the rest.
    std::vector<std::string_view> rest;
    std::string_view named_root;
    bool options = true;
    int status = -1;
    for (std::size_t i = 0; i < words.size(); ++i) {
      if (options && words[i] == "--") options = false;
      if (options && words[i] == "--root") {
        if (i + 1 >= words.size() || words[i + 1].empty()) {
          std::fprintf(stderr, "argus %.*s: --root takes a path or the name of a tree\n", static_cast<int>(verb.size()), verb.data());
          status = 2;
          break;
        }
        named_root = words[++i];
      } else if (options && words[i].starts_with("--root=")) {
        named_root = words[i].substr(7);
      } else {
        rest.push_back(words[i]);
      }
    }
    if (status < 0) status = run(world, rest, named_root, call);
    call.ms = std::chrono::duration_cast<std::chrono::milliseconds>(world.clock.steady() - began).count();
    call.wall = world.clock.wall_seconds();
    call.session = world.environment.variable("CLAUDE_CODE_SESSION_ID").value_or("");
    call.via = "cli";
    call.tool = std::string(verb);
    call.arguments = mcp::Json::array();
    for (const auto w : words) call.arguments.push(mcp::Json::string(std::string(w)));
    if (const auto where = index::locate(world.environment))
      mcp::CallLog(world.files, world.clock, where->cache + "/" + std::string(mcp::calls_directory)).record(call);
    return status;
  }
  if (args[0] == "gc") return gc_command(world, {args.begin() + 1, args.end()});
  if (args[0] == "setup") return setup_command(world, {args.begin() + 1, args.end()});
  const std::string_view word = args[0];
  if (word == "history") {
    std::fputs("argus: history is not available yet\n", stderr);
  } else if (word.find_first_of(" \t") != std::string_view::npos) {
    // Most often a shell variable holding a whole command, which zsh passes as one word.
    std::fprintf(stderr, "argus: \"%.*s\" came as one word, so it is not a command; give the command and its arguments as separate words\n",
                 static_cast<int>(word.size()), word.data());
  } else {
    std::fprintf(stderr, "argus: \"%.*s\" is not a command; argus --help lists them\n", static_cast<int>(word.size()), word.data());
  }
  return 2;
}
