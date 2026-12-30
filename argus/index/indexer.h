//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Brings a root's store up to date with its working tree: lists the file set, finds what changed
// since the store was written (size, mtime and inode first, then the content hash), and publishes
// one segment holding the changes and the removals. A file that stat says is unchanged is not
// read; a structured file that changed is parsed, and its symbols published with it. The reads
// and the parses run on the executor's workers.
//
// Thread safety: none; one caller at a time. Waits: those of the file set, the executor and the
// store's lock.

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "argus/index/file_set.h"
#include "argus/port/executor.h"
#include "argus/port/files.h"
#include "argus/port/log.h"
#include "argus/store/store.h"

namespace argus::index {

struct IndexOptions {
  FileSetOptions file_set;
  std::uint64_t max_parse_bytes = 1 << 20;  // a larger file is searched as text, not parsed
  std::uint64_t max_read_bytes = 64 << 20;  // and only this much of it is read
  std::chrono::milliseconds lock_deadline{10'000};
  // A refresh with more than this many files to read takes the root's build lock for its parse,
  // waiting at most build_wait for another builder, then stats again under it.
  std::size_t shared_build_above = 64;
  std::chrono::milliseconds build_wait{60'000};
};

struct IndexReport {
  bool ok = false;
  std::string error;
  store::Outcome outcome = store::Outcome::nothing_to_do;
  bool from_git = false;            // the file set came from git, not a walk
  std::size_t files = 0;            // in the file set
  std::size_t changed = 0;          // new or changed, published
  std::size_t removed = 0;          // gone from the file set, published
  std::size_t built_elsewhere = 0;  // indexed by another builder while this one waited for it
};

// The structure of a source file in a language (lang::Parser::parse). It is called on the
// executor's workers, given the worker's index; no two calls with the same index overlap.
using Parse = std::function<core::Structure(std::size_t worker, core::Language, std::string_view)>;

class Indexer {
 public:
  Indexer(port::Files& files, FileSet& file_set, store::Store& store, port::Executor& executor, Parse parse, port::Logger log)
      : _files(files), _file_set(file_set), _store(store), _executor(executor), _parse(std::move(parse)), _log(std::move(log)) {}

  IndexReport refresh(const std::string& root, const IndexOptions& options);

 private:
  // A file stat says may have changed, and what its worker made of it.
  struct Examined {
    store::FileRecord record;
    std::vector<std::uint32_t> grams;
    std::vector<core::Symbol> symbols;
    std::vector<core::Occurrence> occurrences;
    std::vector<core::Relation> relations;
    std::vector<core::TermCount> terms;
    bool ok = false;  // read, and so to be published
  };
  void examine(const std::string& root, Examined& e, std::size_t worker, bool headers_are_cpp, const IndexOptions& options);

  port::Files& _files;
  FileSet& _file_set;
  store::Store& _store;
  port::Executor& _executor;
  Parse _parse;
  port::Logger _log;
};

}  // namespace argus::index
