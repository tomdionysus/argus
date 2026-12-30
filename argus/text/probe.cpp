//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/text/probe.h"

#include <cstdlib>
#include <string>

#include "argus/text/match.h"
#include "argus/text/plan.h"
#include "argus/text/trigram.h"

namespace argus::text {

unsigned long long probe(std::string_view bytes) {
  if (bytes.empty()) return 0;
  const ParseOptions options{.ignore_case = (bytes[0] & 1) != 0, .literal = (bytes[0] & 2) != 0};
  bytes.remove_prefix(1);
  const auto split = bytes.find('\0');
  const std::string_view pattern = bytes.substr(0, split);
  const std::string_view text = split == std::string_view::npos ? std::string_view{} : bytes.substr(split + 1);

  std::string error;
  const auto regex = parse_regex(pattern, options, error);
  if (!regex) return error.size();
  unsigned long long seen = describe(*regex).size();
  const TrigramQuery query = plan(*regex);
  seen += describe(query).size();
  auto matcher = Matcher::compile(*regex, error);
  if (!matcher) return seen + error.size();

  bool any = false;
  std::size_t start = 0;
  while (start <= text.size()) {
    const auto end = std::min(text.find('\n', start), text.size());
    if (matcher->matches(text.substr(start, end - start))) {
      any = true;
      ++seen;
    }
    start = end + 1;
  }
  if (any && !accepts(query, trigrams(text))) std::abort();
  return seen;
}

}  // namespace argus::text
