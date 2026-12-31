//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/mcp/roots.h"

namespace argus::mcp {

Roots::~Roots() {
  while (!_roots.empty()) {
    _roots.back().second.close();
    _roots.pop_back();
  }
}

std::optional<Indexed> Roots::refresh(const std::string& root, std::string& error) {
  auto it = _roots.begin();
  while (it != _roots.end() && it->first != root) ++it;
  if (it != _roots.end()) {
    _roots.splice(_roots.begin(), _roots, it);
  } else {
    while (!_roots.empty() && _roots.size() >= _keep) {
      _roots.back().second.close();
      _roots.pop_back();
    }
    _roots.emplace_front(root, _open(root));
  }
  _unfolded = true;
  return _roots.front().second.refresh(error);
}

void Roots::after_answer() {
  if (!_unfolded || _roots.empty()) return;
  _unfolded = false;
  _roots.front().second.fold();
}

std::vector<std::string> Roots::held() const {
  std::vector<std::string> out;
  for (const auto& [root, _] : _roots) out.push_back(root);
  return out;
}

}  // namespace argus::mcp
