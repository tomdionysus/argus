//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/lang/walk.h"

#include <algorithm>
#include <cstring>
#include <iterator>

#include "argus/core/text.h"
#include "argus/lang/parser.h"

namespace argus::lang {

std::string_view type_of(TSNode node) { return ts_node_type(node); }

TSNode field(TSNode node, const char* name) { return ts_node_child_by_field_name(node, name, static_cast<std::uint32_t>(std::strlen(name))); }

std::string one_line(std::string_view text) {
  std::string out;
  bool space = false;
  for (const char c : text) {
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') {
      space = !out.empty();
      continue;
    }
    if (space) out += ' ';
    space = false;
    out += c;
  }
  if (!out.empty() && out.back() == ';') out.pop_back();
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return core::clip(out, max_signature);
}

std::string_view first_line(std::string_view text) { return text.substr(0, text.find('\n')); }

std::uint32_t last_row(TSNode node) {
  const TSPoint start = ts_node_start_point(node);
  const TSPoint end = ts_node_end_point(node);
  return (end.column == 0 && end.row > start.row) ? end.row - 1 : end.row;
}

void Walk::occurrences(TSNode root) {
  std::vector<std::size_t> order(_ranges.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
    return _ranges[a].first != _ranges[b].first ? _ranges[a].first < _ranges[b].first : _ranges[a].second > _ranges[b].second;
  });
  std::vector<bool> named(_ranges.size(), false);
  std::vector<std::size_t> open;
  std::size_t next = 0;
  // The path from the root to the cursor's node, and the field each node is of its parent.
  std::vector<TSNode> nodes{root};
  std::vector<const char*> fields{nullptr};
  TSTreeCursor cursor = ts_tree_cursor_new(root);
  for (bool more = true; more;) {
    const TSNode node = nodes.back();
    const std::string_view parent_type = nodes.size() > 1 ? type_of(nodes[nodes.size() - 2]) : std::string_view();
    // The definitions open at this node: a walk in order never goes back.
    const std::uint32_t at = ts_node_start_byte(node);
    for (; next < order.size() && _ranges[order[next]].first <= at; ++next) {
      while (!open.empty() && _ranges[open.back()].second <= _ranges[order[next]].first) open.pop_back();
      open.push_back(order[next]);
    }
    while (!open.empty() && _ranges[open.back()].second <= at) open.pop_back();
    if (_grammar.declared != nullptr && !open.empty()) declare(node, static_cast<std::int32_t>(open.back()));
    // An identifier of no bytes is one error recovery supposed (MISSING): nothing was written there.
    if (ts_node_end_byte(node) > at && _grammar.is_identifier(type_of(node), parent_type, fields.back())) {
      const std::string_view name = text(node);
      const bool keyword = std::find(_grammar.operators.begin(), _grammar.operators.end(), name) != _grammar.operators.end();
      bool own = keyword;
      // The innermost definitions are all those over the same node (`x, y = 1, 2`).
      for (std::size_t k = open.size(); k-- > 0 && _ranges[open[k]] == _ranges[open.back()];) {
        if (!named[open[k]] && at >= _name_from[open[k]] && _out.symbols[open[k]].name == name) {
          named[open[k]] = true;
          own = true;
          break;
        }
      }
      if (!own) {
        const std::int32_t enclosing = open.empty() ? -1 : static_cast<std::int32_t>(open.back());
        Written how = written(nodes, fields, enclosing);
        _out.occurrences.push_back(
            core::Occurrence{std::string(name), ts_node_start_point(node).row + 1, enclosing, role_of(nodes, fields), how.form, std::move(how.via)});
      }
    }
    if (ts_tree_cursor_goto_first_child(&cursor)) {
      nodes.push_back(ts_tree_cursor_current_node(&cursor));
      fields.push_back(ts_tree_cursor_current_field_name(&cursor));
      continue;
    }
    while (!ts_tree_cursor_goto_next_sibling(&cursor)) {
      if (!ts_tree_cursor_goto_parent(&cursor)) {
        more = false;
        break;
      }
      nodes.pop_back();
      fields.pop_back();
    }
    if (more) {
      nodes.back() = ts_tree_cursor_current_node(&cursor);
      fields.back() = ts_tree_cursor_current_field_name(&cursor);
    }
  }
  ts_tree_cursor_delete(&cursor);
}

core::OccurrenceRole Walk::role_of(const std::vector<TSNode>& nodes, const std::vector<const char*>& fields) const {
  for (std::size_t i = nodes.size() - 1, steps = 0; i > 0 && steps < max_nesting; --i, ++steps) {
    const std::string_view parent = type_of(nodes[i - 1]);
    const char* const at = fields[i];
    const auto step = std::find_if(_grammar.climbs.begin(), _grammar.climbs.end(), [&](const Climb& c) {
      return c.parent == parent && (c.field == nullptr || (at != nullptr && std::strcmp(at, c.field) == 0));
    });
    if (step == _grammar.climbs.end()) break;
    if (step->call) return core::OccurrenceRole::call;
  }
  return core::OccurrenceRole::reference;
}

const Access* Walk::access_at(std::string_view parent, const char* at) const {
  for (const Access& a : _grammar.accesses) {
    if (a.parent == parent && (a.name == nullptr || (at != nullptr && std::strcmp(at, a.name) == 0))) return &a;
  }
  return nullptr;
}

Walk::Written Walk::written(const std::vector<TSNode>& nodes, const std::vector<const char*>& fields, std::int32_t enclosing) const {
  using core::OccurrenceForm;
  // Up through what wraps the name, to what it is the name of.
  std::size_t i = nodes.size() - 1;
  const Access* access = nullptr;
  for (std::size_t steps = 0; i > 0 && steps < max_nesting; --i, ++steps) {
    access = access_at(type_of(nodes[i - 1]), fields[i]);
    if (access == nullptr || access->kind != AccessKind::wrap) break;
  }
  if (i == 0 || access == nullptr || access->kind == AccessKind::wrap) {
    const TSNode node = nodes.back();
    if (type_of(node) == _grammar.variable && local(text(node), enclosing) != nullptr) return {OccurrenceForm::local, {}};
    return {};
  }
  if (access->kind == AccessKind::loose) return {OccurrenceForm::unknown, {}};
  const TSNode holder = field(nodes[i - 1], access->holder);
  if (access->kind == AccessKind::member) return on_receiver(holder, nodes[i], enclosing);
  // A scope: with the scopes outside it, where the grammar nests them outwards (`a::b::name`).
  if (ts_node_is_null(holder)) return {OccurrenceForm::qualified, std::string(_grammar.separator)};  // `::name`, the global scope's
  std::string via = without_arguments(holder);
  for (std::size_t j = i - 1, steps = 0; j > 0 && steps < max_nesting; --j, ++steps) {
    const Access* const outer = access_at(type_of(nodes[j - 1]), fields[j]);
    if (outer == nullptr || outer->kind != AccessKind::scope) break;
    const TSNode more = field(nodes[j - 1], outer->holder);
    if (ts_node_is_null(more) || via.size() > max_via) break;
    via = without_arguments(more) + std::string(_grammar.separator) + via;
  }
  if (via.empty()) return {};
  if (via.size() > max_via) return {OccurrenceForm::unknown, {}};
  return {OccurrenceForm::qualified, std::move(via)};
}

Walk::Written Walk::on_receiver(TSNode holder, TSNode name, std::int32_t enclosing) const {
  using core::OccurrenceForm;
  if (ts_node_is_null(holder)) return {OccurrenceForm::unknown, {}};
  const bool arrow = between(ts_node_end_byte(holder), ts_node_start_byte(name)).find("->") != std::string_view::npos;
  const OccurrenceForm form = arrow ? OccurrenceForm::pointed : OccurrenceForm::member;
  const std::string_view kind = type_of(holder);
  if (_grammar.reach != nullptr) {
    std::string followed = chain(holder, enclosing, 0);
    if (!followed.empty()) {
      const bool root = followed.find('\x1f') == std::string::npos && !followed.ends_with(')') && !followed.ends_with(']');
      if (!root || !followed.starts_with('@')) return {form, std::move(followed)};
      // A local of a declared type: the type the access reaches.
      std::string reached = _grammar.reach(std::string_view(followed).substr(1), arrow);
      if (reached.empty() || reached.size() > max_via) return {OccurrenceForm::unknown, {}};
      return {OccurrenceForm::typed, std::move(reached)};
    }
  }
  const std::string_view written = text(holder);
  if (written.empty() || written.size() > max_via) return {OccurrenceForm::unknown, {}};
  if (kind == _grammar.variable) {
    // A grammar that types no receiver from its local leaves the receiver as written.
    if (const Local* const found = _grammar.reach != nullptr ? local(written, enclosing) : nullptr; found != nullptr) {
      std::string reached = _grammar.reach != nullptr ? _grammar.reach(found->type, arrow) : std::string();
      if (reached.empty() || reached.size() > max_via) return {OccurrenceForm::unknown, {}};
      return {OccurrenceForm::typed, std::move(reached)};
    }
    return {form, std::string(written)};
  }
  if (!_grammar.self.empty() && kind == _grammar.self) return {form, std::string(written)};
  // A receiver that is itself a member of something: `a.b.name` is reached through `.b`.
  for (const Access& a : _grammar.accesses) {
    if (a.kind != AccessKind::member || a.parent != kind || a.name == nullptr) continue;
    const std::string_view member = text(field(holder, a.name));
    if (member.empty() || member.size() >= max_via) break;
    return {form, "." + std::string(member)};
  }
  return {OccurrenceForm::unknown, {}};
}

std::string Walk::chain(TSNode node, std::int32_t enclosing, std::size_t depth) const {
  if (ts_node_is_null(node) || depth > max_nesting) return {};
  const std::string_view kind = type_of(node);
  std::string out;
  if (kind == _grammar.variable) {
    const std::string_view name = text(node);
    if (const Local* const found = local(name, enclosing); found == nullptr) {
      out = name;
    } else if (!ts_node_is_null(found->init)) {
      out = found->chain;
    } else if (!found->type.empty()) {
      out = "@" + found->type;
    }
  } else if (!_grammar.self.empty() && kind == _grammar.self) {
    out = text(node);
  } else if (!_grammar.call.parent.empty() && kind == _grammar.call.parent) {
    if (std::string made = _grammar.made != nullptr ? _grammar.made(node, _source) : std::string(); !made.empty()) {
      out = "@" + made;
    } else {
      out = chain(field(node, _grammar.call.field), enclosing, depth + 1);
      if (!out.empty()) out += "()";
    }
  } else if (!_grammar.conditional.empty() && kind == _grammar.conditional) {
    out = chain(field(node, "consequence"), enclosing, depth + 1);
    if (out != chain(field(node, "alternative"), enclosing, depth + 1)) out.clear();
  } else if (!_grammar.subscript.parent.empty() && kind == _grammar.subscript.parent) {
    out = chain(field(node, _grammar.subscript.field), enclosing, depth + 1);
    if (!out.empty()) out += "[]";
  } else {
    for (const Access& a : _grammar.accesses) {
      if (a.kind != AccessKind::member || a.parent != kind || a.name == nullptr) continue;
      const TSNode holder = field(node, a.holder);
      const TSNode member = field(node, a.name);
      if (ts_node_is_null(holder) || ts_node_is_null(member)) break;
      out = chain(holder, enclosing, depth + 1);
      if (out.empty()) break;
      const bool arrow = between(ts_node_end_byte(holder), ts_node_start_byte(member)).find("->") != std::string_view::npos;
      out += arrow ? "\x1f->" : "\x1f.";
      out += text(member);
      break;
    }
  }
  if (out.size() > max_via) return {};
  return out;
}

void Walk::declare(TSNode node, std::int32_t enclosing) {
  const core::SymbolKind kind = _out.symbols[enclosing].kind;
  if (kind != core::SymbolKind::function && kind != core::SymbolKind::method) return;
  const std::size_t before = _locals_of == enclosing ? _locals.size() : 0;
  if (before >= max_locals) return;
  // A declaration that is the definition itself declares no local.
  if (_name_from[enclosing] == ts_node_start_byte(node) && _ranges[enclosing].second == ts_node_end_byte(node)) return;
  if (_locals_of != enclosing) {
    _locals.clear();
    _locals_of = enclosing;
  }
  const std::size_t from = _locals.size();
  _grammar.declared(node, _source, _locals);
  if (_grammar.reach == nullptr) return;
  // What each new local is taken from, read before the new locals are seen: `auto self = self->x`
  // means an outer `self`.
  std::vector<Local> added(std::make_move_iterator(_locals.begin() + static_cast<std::ptrdiff_t>(from)), std::make_move_iterator(_locals.end()));
  _locals.resize(from);
  for (Local& l : added) {
    if (ts_node_is_null(l.init)) continue;
    l.chain = chain(l.init, enclosing, 0);
    if (!l.chain.empty() && l.element) l.chain += "[]";
    if (l.chain.size() > max_via) l.chain.clear();
  }
  for (Local& l : added) _locals.push_back(std::move(l));
}

const Local* Walk::local(std::string_view name, std::int32_t enclosing) const {
  if (enclosing < 0 || enclosing != _locals_of) return nullptr;
  for (std::size_t i = _locals.size(); i-- > 0;) {
    if (_locals[i].name == name) return &_locals[i];
  }
  return nullptr;
}

std::int32_t Walk::add(core::SymbolKind kind, const std::string& name, const std::string& qualified, std::string signature, TSNode node, Row first_row,
                       std::int32_t parent, TSNode top) {
  if (ts_node_is_null(top)) top = node;
  core::Symbol symbol;
  symbol.kind = kind;
  symbol.name = name;
  symbol.qualified = qualified;
  symbol.signature = std::move(signature);
  symbol.span.first_line = (first_row ? *first_row : ts_node_start_point(top).row) + 1;
  symbol.span.last_line = last_row(node) + 1;
  symbol.doc = doc_above(top);
  symbol.parent = parent;
  _out.symbols.push_back(std::move(symbol));
  _ranges.emplace_back(ts_node_start_byte(top), ts_node_end_byte(node));
  _name_from.push_back(ts_node_start_byte(node));
  return static_cast<std::int32_t>(_out.symbols.size() - 1);
}

std::string Walk::qualify(const std::string& scope, const std::string& name) const {
  if (scope.empty()) return name;
  if (name.empty()) return scope;
  return scope + std::string(_grammar.separator) + name;
}

std::string_view Walk::between(std::uint32_t begin, std::uint32_t end) const {
  if (begin > end || end > _source.size()) return {};
  return _source.substr(begin, end - begin);
}

void Walk::relate(core::RelationKind kind, std::string target, std::int32_t from, TSNode node) {
  if (target.empty()) return;
  _out.relations.push_back(core::Relation{kind, std::move(target), from, ts_node_start_point(node).row + 1});
}

std::string Walk::unquote(TSNode node) const {
  const std::string_view written = text(node);
  if (written.size() < 2) return {};
  const char open = written.front();
  const char close = open == '<' ? '>' : open;
  if ((open != '"' && open != '\'' && open != '`' && open != '<') || written.back() != close) return {};
  return std::string(written.substr(1, written.size() - 2));
}

std::string Walk::without_arguments(TSNode node) const {
  std::string written = one_line(text(node));
  if (!written.ends_with('>')) return written;
  int open = 0;
  for (std::size_t at = written.size(); at-- > 0;) {
    open += written[at] == '>' ? 1 : written[at] == '<' ? -1 : 0;
    if (open != 0) continue;
    written.resize(at);
    while (!written.empty() && written.back() == ' ') written.pop_back();
    return written;
  }
  return {};
}

core::Span Walk::doc_above(TSNode node) const {
  core::Span doc;
  std::uint32_t top = ts_node_start_point(node).row;
  TSNode prev = ts_node_prev_named_sibling(node);
  for (std::size_t i = 0; i < max_nesting && !ts_node_is_null(prev) && _grammar.is_doc(type_of(prev), text(prev)); ++i) {
    if (last_row(prev) + 1 != top) break;
    const TSNode before = ts_node_prev_named_sibling(prev);
    if (!ts_node_is_null(before) && last_row(before) == ts_node_start_point(prev).row) break;
    if (doc.last_line == 0) doc.last_line = last_row(prev) + 1;
    top = ts_node_start_point(prev).row;
    doc.first_line = top + 1;
    prev = before;
  }
  return doc;
}

}  // namespace argus::lang
