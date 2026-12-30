//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/match.h"

#include <algorithm>

#include "argus/core/text.h"

namespace argus::text {

namespace {

constexpr char32_t kNoRune = rune_limit;  // before the line's start, after its end

bool is_word(char32_t r) { return (r >= 'a' && r <= 'z') || (r >= 'A' && r <= 'Z') || (r >= '0' && r <= '9') || r == '_'; }

bool is_letter(char32_t r) { return (r >= 'a' && r <= 'z') || (r >= 'A' && r <= 'Z'); }

// The string a plain-string pattern finds, and whether it is to be found with ASCII case folded.
// Nothing when the pattern is more than a string, or mixes folded and exact letters.
struct Plain {
  std::string text;
  bool fold_letters = false;
  bool exact_letters = false;
};

bool collect(const Regex& r, Plain& out) {
  switch (r.kind) {
    case Regex::Kind::empty:
      return true;
    case Regex::Kind::concat:
      return std::all_of(r.children.begin(), r.children.end(), [&](const Regex& c) { return collect(c, out); });
    case Regex::Kind::runes:
      if (r.ranges.size() == 1 && r.ranges[0].lo == r.ranges[0].hi) {
        const char32_t c = r.ranges[0].lo;
        if (c >= raw_byte_base) return false;  // a raw byte is not to be found inside a valid sequence
        out.exact_letters = out.exact_letters || is_letter(c);
        out.text += encode_rune(c);
        return true;
      }
      if (r.ranges.size() == 2 && r.ranges[0].lo == r.ranges[0].hi && r.ranges[1].lo == r.ranges[1].hi && is_letter(r.ranges[0].lo) &&
          r.ranges[1].lo == r.ranges[0].lo + ('a' - 'A')) {
        out.fold_letters = true;
        out.text.push_back(static_cast<char>(r.ranges[1].lo));
        return true;
      }
      return false;
    default:
      return false;
  }
}

// The runs of single runes a match passes through in sequence: a concatenation's runes, with
// what matches nothing between them (anchors, boundaries) left out of the way. Anything else
// ends a run. Each run is kept ASCII-folded when one of its letters is.
struct Runs {
  std::string best;
  bool best_fold = false;
  std::string current;
  bool current_fold = false;

  void end() {
    if (current.size() > best.size()) {
      best = current;
      best_fold = current_fold;
    }
    current.clear();
    current_fold = false;
  }
  void add(std::string_view text, bool fold) {
    if (fold && !current_fold) {
      current = core::folded(current);
      current_fold = true;
    }
    current += current_fold ? core::folded(text) : std::string(text);
  }
};

void runs_of(const Regex& r, Runs& out) {
  switch (r.kind) {
    case Regex::Kind::empty:
    case Regex::Kind::line_start:
    case Regex::Kind::line_end:
    case Regex::Kind::word_boundary:
    case Regex::Kind::not_word_boundary:
      return;
    case Regex::Kind::concat:
      for (const Regex& c : r.children) runs_of(c, out);
      return;
    case Regex::Kind::runes:
      if (r.ranges.size() == 1 && r.ranges[0].lo == r.ranges[0].hi && r.ranges[0].lo < raw_byte_base) {
        out.add(encode_rune(r.ranges[0].lo), false);
        return;
      }
      if (r.ranges.size() == 2 && r.ranges[0].lo == r.ranges[0].hi && r.ranges[1].lo == r.ranges[1].hi && is_letter(r.ranges[0].lo) &&
          r.ranges[1].lo == r.ranges[0].lo + ('a' - 'A')) {
        out.add(std::string(1, static_cast<char>(r.ranges[1].lo)), true);
        return;
      }
      out.end();
      return;
    default:
      out.end();
      return;
  }
}

// The strings one of which every match of `r` holds: one per branch of an alternation, or
// the longest run otherwise. Empty when some branch has no run of two bytes.
std::vector<std::pair<std::string, bool>> required_of(const Regex& r) {
  std::vector<std::pair<std::string, bool>> out;
  if (r.kind == Regex::Kind::alternate) {
    for (const Regex& branch : r.children) {
      auto found = required_of(branch);
      if (found.empty()) return {};
      out.insert(out.end(), found.begin(), found.end());
    }
    return out;
  }
  Runs runs;
  runs_of(r, runs);
  runs.end();
  if (runs.best.size() >= 2) out.emplace_back(std::move(runs.best), runs.best_fold);
  return out;
}

bool holds_folded(std::string_view line, std::string_view needle) {
  return std::search(line.begin(), line.end(), needle.begin(), needle.end(), [](char a, char b) { return core::fold(a) == b; }) != line.end();
}

}  // namespace

std::optional<Matcher> Matcher::compile(const Regex& regex, std::string& error) {
  Matcher m;
  Plain plain;
  if (collect(regex, plain) && !(plain.fold_letters && plain.exact_letters)) {
    m._literal = std::move(plain.text);
    m._literal_fold = plain.fold_letters;
    return m;
  }
  if (!m.emit(regex) || m.add({Op::match}) == UINT32_MAX) {
    error = "pattern needs more than " + std::to_string(max_program) + " instructions to match";
    return std::nullopt;
  }
  m._seen.assign(m._program.size(), 0);
  for (auto& [text, fold] : required_of(regex)) m._required.push_back({std::move(text), fold});
  return m;
}

std::uint32_t Matcher::add(Inst inst) {
  if (_too_large || _program.size() >= max_program) {
    _too_large = true;
    return UINT32_MAX;
  }
  _program.push_back(inst);
  return static_cast<std::uint32_t>(_program.size() - 1);
}

bool Matcher::emit(const Regex& r) {
  if (_too_large) return false;
  const auto here = [&] { return static_cast<std::uint32_t>(_program.size()); };
  switch (r.kind) {
    case Regex::Kind::empty:
      return true;
    case Regex::Kind::line_start:
      return add({Op::line_start}) != UINT32_MAX;
    case Regex::Kind::line_end:
      return add({Op::line_end}) != UINT32_MAX;
    case Regex::Kind::word_boundary:
      return add({Op::word_boundary}) != UINT32_MAX;
    case Regex::Kind::not_word_boundary:
      return add({Op::not_word_boundary}) != UINT32_MAX;
    case Regex::Kind::runes: {
      const auto first = static_cast<std::uint32_t>(_ranges.size());
      _ranges.insert(_ranges.end(), r.ranges.begin(), r.ranges.end());
      return add({Op::runes, first, static_cast<std::uint32_t>(_ranges.size())}) != UINT32_MAX;
    }
    case Regex::Kind::concat:
      return std::all_of(r.children.begin(), r.children.end(), [&](const Regex& c) { return emit(c); });
    case Regex::Kind::alternate: {
      // split L1, next; L1: a; jump end; next: split L2, ...; the last branch falls through.
      std::vector<std::uint32_t> jumps;
      for (std::size_t i = 0; i < r.children.size(); ++i) {
        if (i + 1 < r.children.size()) {
          const auto split = add({Op::split});
          if (split == UINT32_MAX) return false;
          _program[split].x = here();
          if (!emit(r.children[i])) return false;
          const auto jump = add({Op::jump});
          if (jump == UINT32_MAX) return false;
          jumps.push_back(jump);
          _program[split].y = here();
        } else if (!emit(r.children[i])) {
          return false;
        }
      }
      for (const auto j : jumps) _program[j].x = here();
      return true;
    }
    case Regex::Kind::repeat: {
      const Regex& x = r.children[0];
      for (int i = 0; i < r.min; ++i) {
        if (!emit(x)) return false;
      }
      if (r.max < 0) {
        // loop: split body, out; body: x; jump loop.
        const auto loop = add({Op::split});
        if (loop == UINT32_MAX) return false;
        _program[loop].x = here();
        if (!emit(x)) return false;
        if (add({Op::jump, loop}) == UINT32_MAX) return false;
        _program[loop].y = here();
        return true;
      }
      std::vector<std::uint32_t> splits;
      for (int i = r.min; i < r.max; ++i) {
        const auto split = add({Op::split});
        if (split == UINT32_MAX) return false;
        _program[split].x = here();
        splits.push_back(split);
        if (!emit(x)) return false;
      }
      for (const auto s : splits) _program[s].y = here();
      return true;
    }
  }
  return false;
}

void Matcher::follow(std::uint32_t start, std::vector<std::uint32_t>& list, std::size_t at, char32_t before, char32_t after, std::string_view line) {
  _stack.clear();
  _stack.push_back(start);
  while (!_stack.empty()) {
    const auto pc = _stack.back();
    _stack.pop_back();
    if (_seen[pc] == _step) continue;
    _seen[pc] = _step;
    const Inst& inst = _program[pc];
    switch (inst.op) {
      case Op::jump:
        _stack.push_back(inst.x);
        break;
      case Op::split:
        _stack.push_back(inst.y);
        _stack.push_back(inst.x);
        break;
      case Op::line_start:
        if (at == 0) _stack.push_back(pc + 1);
        break;
      case Op::line_end:
        if (at == line.size()) _stack.push_back(pc + 1);
        break;
      case Op::word_boundary:
      case Op::not_word_boundary: {
        const bool boundary = is_word(before) != is_word(after);
        if (boundary == (inst.op == Op::word_boundary)) _stack.push_back(pc + 1);
        break;
      }
      case Op::runes:
      case Op::match:
        list.push_back(pc);
        break;
    }
  }
}

bool Matcher::run(std::string_view line) {
  std::size_t at = 0;
  char32_t before = kNoRune;
  _next.clear();
  while (true) {
    ++_step;
    std::size_t length = 0;
    const char32_t after = at < line.size() ? decode_rune(line, at, length) : kNoRune;
    _current.clear();
    for (const auto pc : _next) follow(pc, _current, at, before, after, line);
    follow(0, _current, at, before, after, line);
    _next.clear();
    for (const auto pc : _current) {
      const Inst& inst = _program[pc];
      if (inst.op == Op::match) return true;
      if (after == kNoRune) continue;
      const auto first = _ranges.begin() + inst.x;
      const auto last = _ranges.begin() + inst.y;
      const auto it = std::upper_bound(first, last, after, [](char32_t r, const RuneRange& range) { return r < range.lo; });
      if (it != first && after <= std::prev(it)->hi) _next.push_back(pc + 1);
    }
    if (after == kNoRune) return false;
    before = after;
    at += length;
  }
}

bool Matcher::literal_match(std::string_view line) const {
  const std::string& needle = *_literal;
  if (needle.empty()) return true;
  if (!_literal_fold) return line.find(needle) != std::string_view::npos;
  return holds_folded(line, needle);
}

bool Matcher::matches(std::string_view line) {
  // Finding the bytes is finding the runes: the string is valid UTF-8 and starts on a byte that
  // cannot continue a sequence, so wherever its bytes occur the line's runes begin there too.
  if (_literal) return literal_match(line);
  if (!_required.empty()) {
    const bool held = std::any_of(_required.begin(), _required.end(),
                                  [&](const Required& r) { return r.fold ? holds_folded(line, r.text) : line.find(r.text) != std::string_view::npos; });
    if (!held) return false;
  }
  return run(line);
}

std::vector<std::string> Matcher::required() const {
  std::vector<std::string> out;
  for (const Required& r : _required) out.push_back(r.text);
  return out;
}

}  // namespace argus::text
