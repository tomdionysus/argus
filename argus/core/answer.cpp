//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/core/answer.h"

#include <algorithm>

namespace argus::core {

Answer::Answer(std::size_t budget_tokens) : _limit(std::clamp<std::size_t>(budget_tokens, 50, max_budget) * 4) {}

bool Answer::line(std::string_view text, std::size_t results, Origin origin) {
  if (_full || _text.size() + text.size() + 1 > _limit) {
    _full = true;
    _omitted[static_cast<std::size_t>(origin)] += results;
    return false;
  }
  _text.append(text);
  _text.push_back('\n');
  return true;
}

void Answer::omit(std::size_t count, Origin origin) { _omitted[static_cast<std::size_t>(origin)] += count; }

void Answer::force(std::string_view text) {
  _text.append(text);
  _text.push_back('\n');
}

std::string Answer::finish(std::string_view narrow) const {
  std::string out = _text;
  const std::size_t tests = _omitted[static_cast<std::size_t>(Origin::test)];
  const std::size_t vendored = _omitted[static_cast<std::size_t>(Origin::vendored)];
  if (const std::size_t all = omitted(); all > 0) {
    out += "... " + std::to_string(all) + " more not shown";
    if (tests == all) {
      out += ", all in tests";
    } else if (vendored == all) {
      out += ", all in vendored code";
    } else if (tests + vendored > 0) {
      out += " (";
      if (tests > 0) out += std::to_string(tests) + " in tests";
      if (vendored > 0) out += (tests > 0 ? ", " : "") + std::to_string(vendored) + " in vendored code";
      out += ")";
    }
    if (!narrow.empty()) out += "; narrow with " + std::string(narrow);
    out += " or raise budget\n";
  }
  return out;
}

}  // namespace argus::core
