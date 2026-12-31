//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// What every language's walk of a syntax tree shares, inside `lang` only: adding a definition
// with its span and doc comment, and the walk that collects occurrences. Each language's walk is
// a table of the definitions its grammar spells, in its own file.

#include <tree_sitter/api.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "argus/core/model.h"

namespace argus::lang {

using Row = std::optional<std::uint32_t>;

std::string_view type_of(TSNode node);
TSNode field(TSNode node, const char* name);

// Whitespace runs folded to one space, trimmed, one trailing ';' dropped, cut to the bound.
std::string one_line(std::string_view text);

// The text up to its first line break.
std::string_view first_line(std::string_view text);

// The last row a node holds text on: one that ends at the start of a line ends on the row before.
std::uint32_t last_row(TSNode node);

// A step up from a node that is `parent`'s `field` (any child, when null). A name climbs while
// steps match; reaching a step marked `call` makes it a call.
struct Climb {
  std::string_view parent;
  const char* field;
  bool call;
};

// How a name that is `parent`'s `name` is reached: on a receiver (`x.name`), through a scope
// (`a::name`), wrapped (the name of `f<T>`, which is reached as the wrapper is), or loosely (a
// designated initialiser, which names a member of a type it does not say). `holder` is the field
// of the receiver or the scope.
enum class AccessKind : std::uint8_t { member, scope, wrap, loose };

struct Access {
  std::string_view parent;
  const char* name;
  const char* holder;
  AccessKind kind;
};

// A local or a parameter, with its type as written; empty when the declaration does not say. One
// declared `auto`, or captured by a lambda as `x = e`, has instead the expression it is taken
// from, `init`, and is an element of it with `element` (a range-for's); the walk keeps the
// receiver chain of that expression in `chain`.
struct Local {
  std::string name;
  std::string type;
  TSNode init{};
  bool element = false;
  std::string chain;
};

// A node that applies its `field` child: a call (`f(x)`) or a subscript (`a[i]`).
struct Applied {
  std::string_view parent;
  const char* field;
};

// A via longer than this says nothing: the use is recorded as unknown. Locals past the bound in
// one definition are not kept, and are read as bare names.
inline constexpr std::size_t max_via = 128;
inline constexpr std::size_t max_locals = 1024;

struct Grammar {
  std::string_view separator;  // between a scope and a name in a qualified name
  bool (*is_identifier)(std::string_view type, std::string_view parent_type, const char* field);
  bool (*is_doc)(std::string_view type, std::string_view text);  // a comment that can document what follows
  std::span<const Climb> climbs;
  std::span<const Access> accesses;
  std::string_view self;      // the node that is `this` or `self`, where it is not a plain name
  std::string_view variable;  // the node of a name that can be a local
  // The locals and parameters `node` declares, added to `out`; null where the walk reads none.
  void (*declared)(TSNode node, std::string_view source, std::vector<Local>& out);
  // The type `x.name` (`x->name` with `arrow`) reaches for an x declared with `type`; null as above.
  std::string (*reach)(std::string_view type, bool arrow);
  std::span<const std::string_view> operators;  // names the grammar reads as identifiers that are the language's own: never kept
  // Where a receiver chain is followed (a grammar with `reach`), how a receiver is called and subscripted.
  Applied call;
  Applied subscript;
  // The type a call makes, as a declaration would write it (`std::make_unique<T>(x)` makes a
  // `std::unique_ptr<T>`); empty for any other call. Null where the grammar knows none.
  std::string (*made)(TSNode call, std::string_view source);
  // The node of a conditional, `c ? a : b`, whose arms are one receiver when they chain alike.
  std::string_view conditional;
};

class Walk {
 public:
  Walk(const Grammar& grammar, std::string_view source, core::Structure& out) : _grammar(grammar), _source(source), _out(out) {}

  // Every identifier in the tree, in order, but each definition's own name: the first identifier
  // spelt as its name inside it, where it is the innermost definition.
  void occurrences(TSNode root);

 protected:
  // `node` is the definition, which ends its span and holds its own name; `top`, when given, starts
  // its span and has its doc comment above it (an export, attributes, decorators). The
  // occurrences from `top` to the end of `node` are the definition's.
  std::int32_t add(core::SymbolKind kind, const std::string& name, const std::string& qualified, std::string signature, TSNode node, Row first_row,
                   std::int32_t parent, TSNode top = TSNode{});

  std::string qualify(const std::string& scope, const std::string& name) const;
  std::string_view text(TSNode node) const { return between(ts_node_start_byte(node), ts_node_end_byte(node)); }
  std::string_view between(std::uint32_t begin, std::uint32_t end) const;

  // The text from `from`'s start to `to`'s, on one line: a signature that stops before a body.
  std::string head(TSNode from, TSNode to) const { return one_line(between(ts_node_start_byte(from), ts_node_start_byte(to))); }

  // The run of comments just above a node, with no blank line between; a comment that trails code
  // on its own first line belongs to that code.
  core::Span doc_above(TSNode node) const;

  // An edge from the file, or from symbol `from` when it is not -1, on `node`'s first line. An
  // empty target is dropped.
  void relate(core::RelationKind kind, std::string target, std::int32_t from, TSNode node);

  // A string literal's text without its quotes; empty when `node` is not quoted.
  std::string unquote(TSNode node) const;

  // A type as written, on one line, less a trailing argument list in angle brackets.
  std::string without_arguments(TSNode node) const;

  const Grammar& _grammar;
  std::string_view _source;
  core::Structure& _out;

 private:
  struct Written {
    core::OccurrenceForm form = core::OccurrenceForm::bare;
    std::string via;
  };

  core::OccurrenceRole role_of(const std::vector<TSNode>& nodes, const std::vector<const char*>& fields) const;

  // How the name at the end of the path was written, inside symbol `enclosing`.
  Written written(const std::vector<TSNode>& nodes, const std::vector<const char*>& fields, std::int32_t enclosing) const;
  Written on_receiver(TSNode holder, TSNode name, std::int32_t enclosing) const;
  // The receiver chain `node` is (core/model.h, OccurrenceForm::member), or empty when it is none
  // the walk follows.
  std::string chain(TSNode node, std::int32_t enclosing, std::size_t depth) const;
  const Access* access_at(std::string_view parent, const char* at) const;

  // Keeps what `node` declares as locals of `enclosing`, when that is a function or a method and
  // `node` is not the definition itself. The locals kept are those of one definition at a time.
  void declare(TSNode node, std::int32_t enclosing);
  const Local* local(std::string_view name, std::int32_t enclosing) const;

  std::vector<std::pair<std::uint32_t, std::uint32_t>> _ranges;  // each symbol's extent from `top`, in bytes
  std::vector<std::uint32_t> _name_from;                         // where its own name may start: its node, past decorators
  std::vector<Local> _locals;
  std::int32_t _locals_of = -1;
};

// Each fills `out` from a parsed tree of `source`. The C family's needs the parser, to parse
// again past a break at file scope.
// `parsed` is `source` as the parser read it, which may have its annotation macros blanked.
void walk_c_family(TSParser* parser, std::string_view source, std::string_view parsed, TSNode root, core::Structure& out);

// `source` with the C family's annotation macros blanked byte for byte, newlines kept, so that the
// parser sees the declarations they annotate: an export macro between `class`, `struct` or `union`
// and the name, and a call-shaped macro after a declarator (`_m GUARDED_BY(m);`). Empty when
// there is none.
std::string blank_annotation_macros(std::string_view source);
void walk_script(std::string_view source, TSNode root, core::Structure& out);  // JavaScript, TypeScript, TSX
void walk_rust(std::string_view source, TSNode root, core::Structure& out);
void walk_python(std::string_view source, TSNode root, core::Structure& out);
void walk_shell(std::string_view source, TSNode root, core::Structure& out);

}  // namespace argus::lang
