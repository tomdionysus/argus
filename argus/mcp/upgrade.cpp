//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/upgrade.h"

#include <exception>
#include <memory>
#include <string_view>
#include <vector>

namespace argus::mcp {

namespace {

constexpr std::size_t kMaxVersionOutput = 256;
constexpr std::size_t kMaxIndexOutput = 64 * 1024;
constexpr std::size_t kMaxKept = 256;

// "argus x.y.z" and a newline, as --version prints it; nothing else is a version.
std::string version_in(std::string_view out) {
  constexpr std::string_view prefix = "argus ";
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) out.remove_suffix(1);
  if (!out.starts_with(prefix)) return {};
  out.remove_prefix(prefix.size());
  if (out.empty() || out.find_first_not_of("0123456789.") != std::string_view::npos) return {};
  return std::string(out);
}

std::string why(const port::ProcessResult& result) {
  if (!result.started) return "it could not be started";
  if (result.timed_out) return "it gave no answer in time";
  std::string err(result.err);
  while (!err.empty() && (err.back() == '\n' || err.back() == '\r')) err.pop_back();
  if (result.status != 0) return "it exited with " + std::to_string(result.status) + (err.empty() ? "" : ": " + err);
  return "it printed no version";
}

}  // namespace

Upgrade::Upgrade(port::Files& files, port::Process& process, port::Executor& background, port::Logger log, std::string executable, std::string version,
                 std::string root, std::string cache)
    : _files(files),
      _process(process),
      _background(background),
      _log(std::move(log)),
      _executable(std::move(executable)),
      _version(std::move(version)),
      _root(std::move(root)),
      _cache(std::move(cache)) {
  if (!_executable.empty()) _known = identity();
}

Upgrade::Identity Upgrade::identity() const {
  try {
    const auto info = _files.stat(_executable);
    if (!info.regular) return {};
    return Identity{true, info.inode, info.size, info.mtime_ns};
  } catch (const std::exception&) {
    return {};
  }
}

void Upgrade::after_answer(bool quiet, const std::string& state) {
  if (_executable.empty()) return;
  Phase phase;
  std::string ready;
  {
    core::Lock lock(_mutex);
    phase = _phase;
    ready = _ready;
    if (_again && phase == Phase::idle) _known = {};  // checked again, as if it had just changed
    _again = false;
  }
  if (phase == Phase::checking) return;
  const Identity now = identity();
  if (phase == Phase::ready) {
    if (!quiet && now == _known) return;
    core::Lock lock(_mutex);
    _phase = Phase::idle;
  }
  if (phase == Phase::ready && now == _known) {
    _log.info("moving to argus " + ready + " (" + _executable + ")");
    const std::string error = _process.replace({_executable, "mcp", "--resume", state});
    // Here only if the exec failed: this file is not tried again until it changes.
    _log.error("cannot run argus " + ready + ": " + error + "; staying at " + _version);
    return;
  }
  if (!now.exists || now == _known) return;
  _known = now;
  {
    core::Lock lock(_mutex);
    _phase = Phase::checking;
  }
  _background.post([this] { check(); });
  // A check that has already passed is acted on at this quiet moment, not the next one.
  {
    core::Lock lock(_mutex);
    if (_phase != Phase::ready) return;
  }
  after_answer(quiet, state);
}

std::string Upgrade::stale_note() const {
  if (_executable.empty()) return {};
  Phase phase;
  std::string ready;
  {
    core::Lock lock(_mutex);
    phase = _phase;
    ready = _ready;
  }
  const Identity now = identity();
  const bool noticed = phase != Phase::idle;
  if (!noticed && (!now.exists || now == _known)) return {};
  const std::string newer = phase == Phase::ready ? "argus " + ready : std::string("a newer binary");
  return "argus " + _version + " answered; " + newer + " is installed and takes over shortly\n";
}

std::string Upgrade::kept_version(const Identity& binary) {
  if (_cache.empty()) return {};
  const auto kept = _files.read(_cache + "/upgrade-version", kMaxKept);
  if (!kept) return {};
  const std::string want = std::to_string(binary.inode) + " " + std::to_string(binary.size) + " " + std::to_string(binary.mtime_ns) + " ";
  if (!kept->starts_with(want)) return {};
  return version_in("argus " + kept->substr(want.size()));
}

void Upgrade::keep_version(const Identity& binary, const std::string& version) {
  if (_cache.empty()) return;
  _files.write_atomic(_cache + "/upgrade-version",
                      std::to_string(binary.inode) + " " + std::to_string(binary.size) + " " + std::to_string(binary.mtime_ns) + " " + version + "\n");
}

void Upgrade::check() {
  Phase next = Phase::idle;
  std::string version;
  try {
    // Held until the check ends, children and all; flock, so a holder that dies holds nothing.
    std::unique_ptr<port::FileLock> held;
    if (!_cache.empty()) {
      _files.make_directories(_cache);
      held = _files.lock(_cache + "/upgrade.lock", kUpgradeLockDeadline);
      if (!held) {
        _log.info("another server is checking a new binary; this one checks after its next answer");
        core::Lock lock(_mutex);
        _phase = Phase::idle;
        _again = true;
        return;
      }
    }
    const Identity binary = identity();
    version = binary.exists ? kept_version(binary) : "";
    if (version.empty()) {
      const auto said = _process.run({_executable, "--version"}, _root, kUpgradeCheckDeadline, kMaxVersionOutput);
      version = said.started && !said.timed_out && said.status == 0 ? version_in(said.out) : "";
      if (version.empty()) _log.warning(_executable + " changed, but " + why(said) + "; staying at " + _version);
      if (!version.empty() && binary.exists && binary == identity()) keep_version(binary, version);
    }
    if (!version.empty() && version != _version) {
      const auto indexed = _process.run({_executable, "index", "--background"}, _root, kUpgradeIndexDeadline, kMaxIndexOutput);
      if (!indexed.started || indexed.timed_out || indexed.status != 0) {
        _log.warning("argus " + version + " could not index " + _root + " before taking over (" + why(indexed) + "); it will on its first call");
      }
      next = Phase::ready;
    }
  } catch (const std::exception& e) {
    _log.warning(std::string("checking the new binary failed: ") + e.what() + "; staying at " + _version);
  }
  core::Lock lock(_mutex);
  _ready = version;
  _phase = next;
}

}  // namespace argus::mcp
