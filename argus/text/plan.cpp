//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/plan.h"

#include <algorithm>
#include <optional>
#include <set>

#include "argus/core/text.h"
#include "argus/text/trigram.h"

namespace argus::text {

namespace {

using Query = TrigramQuery;
using Op = TrigramQuery::Op;
using Strings = std::set<std::string>;

constexpr std::size_t kMaxExact = 16;    // strings in an exact set
constexpr std::size_t kMaxString = 64;   // bytes in a string of an exact set
constexpr std::size_t kMaxAffixes = 64;  // strings in a prefix, suffix or join set
constexpr std::uint64_t kMaxRunes = 64;  // runes in a class enumerated as strings

Query none() {
  Query q;
  q.op = Op::none;
  return q;
}

void normalise(Query& q) {
  std::sort(q.trigrams.begin(), q.trigrams.end());
  q.trigrams.erase(std::unique(q.trigrams.begin(), q.trigrams.end()), q.trigrams.end());
  // Absorption: x and (x or y) is x; x or (x and y) is x.
  const auto shares = [&](const Query& sub) {
    return std::any_of(sub.trigrams.begin(), sub.trigrams.end(), [&](std::uint32_t t) { return std::binary_search(q.trigrams.begin(), q.trigrams.end(), t); });
  };
  q.subs.erase(std::remove_if(q.subs.begin(), q.subs.end(), shares), q.subs.end());
  std::sort(q.subs.begin(), q.subs.end(), [](const Query& a, const Query& b) { return describe(a) < describe(b); });
  q.subs.erase(std::unique(q.subs.begin(), q.subs.end()), q.subs.end());
  if (q.trigrams.empty() && q.subs.empty()) {
    q = q.op == Op::all_of ? Query{} : none();
  } else if (q.trigrams.empty() && q.subs.size() == 1) {
    Query only = std::move(q.subs[0]);
    q = std::move(only);
  } else if (q.subs.empty() && q.trigrams.size() == 1) {
    q.op = Op::all_of;
  }
}

Query combine(Query a, Query b, Op op) {
  Query out;
  out.op = op;
  for (Query* q : {&a, &b}) {
    if (q->op == op || (q->subs.empty() && q->trigrams.size() == 1)) {
      out.trigrams.insert(out.trigrams.end(), q->trigrams.begin(), q->trigrams.end());
      for (auto& s : q->subs) out.subs.push_back(std::move(s));
    } else {
      out.subs.push_back(std::move(*q));
    }
  }
  normalise(out);
  return out;
}

Query both(Query a, Query b) {
  if (a.op == Op::none || b.op == Op::none) return none();
  if (a.op == Op::all) return b;
  if (b.op == Op::all) return a;
  return combine(std::move(a), std::move(b), Op::all_of);
}

Query either(Query a, Query b) {
  if (a.op == Op::all || b.op == Op::all) return Query{};
  if (a.op == Op::none) return b;
  if (b.op == Op::none) return a;
  return combine(std::move(a), std::move(b), Op::any_of);
}

Query of_string(const std::string& s) {
  Query q;
  for (std::size_t i = 0; i + 2 < s.size(); ++i) {
    if (s[i] == '\n' || s[i + 1] == '\n' || s[i + 2] == '\n') continue;
    q.trigrams.push_back(trigram(s[i], s[i + 1], s[i + 2]));
  }
  if (q.trigrams.empty()) return Query{};
  q.op = Op::all_of;
  normalise(q);
  return q;
}

// A file holding a match holds one of the strings.
Query of_set(const Strings& set) {
  Query q = none();
  for (const auto& s : set) {
    q = either(std::move(q), of_string(s));
    if (q.op == Op::all) break;
  }
  return q;
}

std::string encode(char32_t rune) { return core::folded(encode_rune(rune)); }

struct Info {
  bool can_empty = false;
  std::optional<Strings> exact;  // every match is one of these; empty when nothing can match
  Strings prefix{""};            // with no exact set: every match starts with one of these
  Strings suffix{""};            // and ends with one of these
  Query match;                   // what a file holding a match must hold, beyond the sets
};

Info exactly(Strings set, bool can_empty) {
  Info i;
  i.can_empty = can_empty;
  i.exact = std::move(set);
  return i;
}

Info anything(bool can_empty) {
  Info i;
  i.can_empty = can_empty;
  return i;
}

// Every pairing of a string of `a` with one of `b`, or nothing when there would be too many.
std::optional<Strings> cross(const Strings& a, const Strings& b, std::size_t max_count, std::size_t max_length) {
  if (a.size() * b.size() > max_count) return std::nullopt;
  Strings out;
  for (const auto& x : a) {
    for (const auto& y : b) {
      if (x.size() + y.size() > max_length) return std::nullopt;
      out.insert(x + y);
    }
  }
  return out;
}

Strings heads(const Strings& set) {
  Strings out;
  for (const auto& s : set) out.insert(s.substr(0, 2));
  return out;
}

Strings tails(const Strings& set) {
  Strings out;
  for (const auto& s : set) out.insert(s.size() <= 2 ? s : s.substr(s.size() - 2));
  return out;
}

const Strings& prefix_of(const Info& i) { return i.exact ? *i.exact : i.prefix; }
const Strings& suffix_of(const Info& i) { return i.exact ? *i.exact : i.suffix; }

// With no exact set: fold the trigrams the prefixes and suffixes hold into the match, then keep
// only the two bytes of each that a join can extend.
void simplify(Info& i) {
  i.match = both(std::move(i.match), of_set(i.prefix));
  i.match = both(std::move(i.match), of_set(i.suffix));
  i.prefix = heads(i.prefix);
  i.suffix = tails(i.suffix);
  for (Strings* set : {&i.prefix, &i.suffix}) {
    if (set->count("") > 0 || set->size() > kMaxAffixes) *set = Strings{""};
  }
}

// Give up the exact set, keeping what it says in the match, the prefixes and the suffixes.
void close(Info& i) {
  if (!i.exact) return;
  i.match = both(std::move(i.match), of_set(*i.exact));
  i.prefix = *i.exact;
  i.suffix = *i.exact;
  i.exact.reset();
  if (i.prefix.empty()) i.match = none();
  if (i.prefix.empty()) i.prefix = i.suffix = Strings{""};
  simplify(i);
}

Info concat(Info x, Info y) {
  if (x.exact && y.exact) {
    if (auto joined = cross(*x.exact, *y.exact, kMaxExact, kMaxString)) {
      Info out = exactly(std::move(*joined), x.can_empty && y.can_empty);
      out.match = both(std::move(x.match), std::move(y.match));
      return out;
    }
  }
  Info out = anything(x.can_empty && y.can_empty);
  out.match = both(std::move(x.match), std::move(y.match));
  if (x.exact) out.match = both(std::move(out.match), of_set(*x.exact));
  if (y.exact) out.match = both(std::move(out.match), of_set(*y.exact));
  if ((x.exact && x.exact->empty()) || (y.exact && y.exact->empty())) {
    out.match = none();
    return out;
  }
  if (auto join = cross(tails(suffix_of(x)), heads(prefix_of(y)), kMaxAffixes, 4)) out.match = both(std::move(out.match), of_set(*join));
  if (x.exact) {
    auto p = cross(*x.exact, heads(prefix_of(y)), kMaxAffixes, kMaxString + 2);
    out.prefix = p ? std::move(*p) : *x.exact;
  } else {
    out.prefix = x.prefix;
    if (x.can_empty) out.prefix.insert(prefix_of(y).begin(), prefix_of(y).end());
  }
  if (y.exact) {
    auto s = cross(tails(suffix_of(x)), *y.exact, kMaxAffixes, kMaxString + 2);
    out.suffix = s ? std::move(*s) : *y.exact;
  } else {
    out.suffix = y.suffix;
    if (y.can_empty) out.suffix.insert(suffix_of(x).begin(), suffix_of(x).end());
  }
  simplify(out);
  return out;
}

Info alternate(Info x, Info y) {
  if (x.exact && y.exact) {
    Strings joined = *x.exact;
    joined.insert(y.exact->begin(), y.exact->end());
    if (joined.size() <= kMaxExact) {
      Info out = exactly(std::move(joined), x.can_empty || y.can_empty);
      out.match = either(std::move(x.match), std::move(y.match));
      return out;
    }
  }
  // A branch that matches nothing adds nothing.
  if (x.exact && x.exact->empty()) return y;
  if (y.exact && y.exact->empty()) return x;
  close(x);
  close(y);
  Info out = anything(x.can_empty || y.can_empty);
  out.match = either(std::move(x.match), std::move(y.match));
  out.prefix = x.prefix;
  out.prefix.insert(y.prefix.begin(), y.prefix.end());
  out.suffix = x.suffix;
  out.suffix.insert(y.suffix.begin(), y.suffix.end());
  simplify(out);
  return out;
}

Info repeat(Info x, int min, int max) {
  if (max == 0) return exactly(Strings{""}, true);
  if (min == 0) {
    if (max == 1 && x.exact) {
      x.exact->insert("");
      x.can_empty = true;
      return x;
    }
    return anything(true);
  }
  if (min == max && x.exact) {
    std::optional<Strings> power = Strings{""};
    for (int i = 0; i < min && power; ++i) power = cross(*power, *x.exact, kMaxExact, kMaxString);
    if (power) {
      Info out = exactly(std::move(*power), x.can_empty);
      out.match = std::move(x.match);
      return out;
    }
  }
  close(x);  // a match holds at least one copy
  return x;
}

Info info(const Regex& r) {
  using Kind = Regex::Kind;
  switch (r.kind) {
    case Kind::empty:
    case Kind::line_start:
    case Kind::line_end:
    case Kind::word_boundary:
    case Kind::not_word_boundary:
      return exactly(Strings{""}, true);
    case Kind::runes: {
      std::uint64_t count = 0;
      for (const RuneRange range : r.ranges) count += range.hi - range.lo + 1;
      const bool newline = std::any_of(r.ranges.begin(), r.ranges.end(), [](RuneRange range) { return range.lo <= '\n' && '\n' <= range.hi; });
      if (count - (newline ? 1 : 0) == 0) return exactly(Strings{}, false);  // a line holds no line break
      if (count > kMaxRunes) return anything(false);
      Strings set;
      for (const RuneRange range : r.ranges) {
        for (char32_t c = range.lo; c <= range.hi; ++c) {
          if (c != '\n') set.insert(encode(c));
        }
      }
      if (set.size() > kMaxExact) return anything(false);
      return exactly(std::move(set), false);
    }
    case Kind::concat: {
      Info out = info(r.children[0]);
      for (std::size_t i = 1; i < r.children.size(); ++i) out = concat(std::move(out), info(r.children[i]));
      return out;
    }
    case Kind::alternate: {
      Info out = info(r.children[0]);
      for (std::size_t i = 1; i < r.children.size(); ++i) out = alternate(std::move(out), info(r.children[i]));
      return out;
    }
    case Kind::repeat:
      return repeat(info(r.children[0]), r.min, r.max);
  }
  return anything(true);
}

std::string spell(std::uint32_t t) {
  constexpr char digits[] = "0123456789abcdef";
  std::string out;
  for (int shift = 16; shift >= 0; shift -= 8) {
    const auto b = static_cast<unsigned char>((t >> shift) & 0xff);
    if (b >= 0x20 && b < 0x7f) {
      out.push_back(static_cast<char>(b));
    } else {
      out += "\\x";
      out.push_back(digits[b >> 4]);
      out.push_back(digits[b & 15]);
    }
  }
  return out;
}

}  // namespace

TrigramQuery plan(const Regex& regex) {
  Info i = info(regex);
  if (i.exact) {
    close(i);
  } else {
    simplify(i);
  }
  return i.match;
}

bool accepts(const TrigramQuery& query, const std::vector<std::uint32_t>& trigrams) {
  const auto holds = [&](std::uint32_t t) { return std::binary_search(trigrams.begin(), trigrams.end(), t); };
  const auto sub = [&](const TrigramQuery& q) { return accepts(q, trigrams); };
  switch (query.op) {
    case Op::all:
      return true;
    case Op::none:
      return false;
    case Op::all_of:
      return std::all_of(query.trigrams.begin(), query.trigrams.end(), holds) && std::all_of(query.subs.begin(), query.subs.end(), sub);
    case Op::any_of:
      return std::any_of(query.trigrams.begin(), query.trigrams.end(), holds) || std::any_of(query.subs.begin(), query.subs.end(), sub);
  }
  return false;
}

std::string describe(const TrigramQuery& query) {
  switch (query.op) {
    case Op::all:
      return "all";
    case Op::none:
      return "none";
    default:
      break;
  }
  if (query.op == Op::all_of && query.subs.empty() && query.trigrams.size() == 1) return spell(query.trigrams[0]);
  std::string out = query.op == Op::all_of ? "and(" : "or(";
  bool first = true;
  for (const std::uint32_t t : query.trigrams) {
    out += (first ? "" : " ") + spell(t);
    first = false;
  }
  for (const auto& sub : query.subs) {
    out += (first ? "" : " ") + describe(sub);
    first = false;
  }
  return out + ")";
}

}  // namespace argus::text
