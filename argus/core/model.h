//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// What Argus knows about a file: the values the parsers produce, the store keeps and the
// queries read. Plain values, no behaviour beyond naming.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace argus::core {

// The version of what the walks give a file: its symbols, occurrences and relations. A store
// records it, and one built under another is built again, since a file whose bytes are unchanged
// otherwise keeps what an older walk made of it. Raise it with any change to a walk's output;
// `Lang.TheStructureVersionPinsTheWalks` fails until it is raised.
inline constexpr std::uint32_t structure_version = 7;

enum class Language : std::uint8_t { none = 0, c, cpp, javascript, typescript, tsx, rust, python, shell, markdown, cmake, yaml };

// How a file is indexed: text only, or text and structure. A file over the size bound is text
// that was not parsed. A binary file is kept in the file table with its metadata only, so that
// status can say what was left out and a restart does not read it again. `deleted` is a newer
// segment's tombstone.
// Where a file stands in a project, by its path: the project's own code, its tests, or code
// vendored from elsewhere. Answers list them in this order, so that a cut falls on the last.
enum class Origin : std::uint8_t { own = 0, test = 1, vendored = 2 };

enum class FileKind : std::uint8_t { text = 0, structured = 1, binary = 2, too_large = 3, deleted = 4 };
std::string_view file_kind_name(FileKind kind);

enum class SymbolKind : std::uint8_t {
  function = 0,
  method,
  class_,
  struct_,
  union_,
  enum_,
  interface,
  trait,
  impl,
  type,
  namespace_,
  module,
  macro,
  variable,
  constant,
  field,
  heading,
  target,
  alias,
};

// An occurrence of a name: a reference, a call, or the name of a definition.
enum class OccurrenceRole : std::uint8_t { reference = 0, call = 1, definition = 2 };

// `exports`: a module names a local declaration in an export statement of its own.
enum class RelationKind : std::uint8_t { include = 0, import, base, implements, exports };

struct Span {
  std::uint32_t first_line = 0;  // 1-based, inclusive
  std::uint32_t last_line = 0;
};

struct Symbol {
  std::string name;
  std::string qualified;  // with its enclosing namespaces and types
  std::string signature;  // one line, trimmed
  SymbolKind kind = SymbolKind::function;
  Span span;
  Span doc;                  // the comments just above it, or {0, 0}
  std::int32_t parent = -1;  // index of the enclosing symbol in the same file, or -1
};

// How a name was written where it is used, which decides what it can be a use of.
enum class OccurrenceForm : std::uint8_t {
  bare = 0,   // `name`
  local,      // `name`, a local or parameter of the definition it is in
  qualified,  // `via::name`: via is the qualifier as written, less template arguments
  // `x.name`: via is `x`, or `.x` when x is itself a member of something. In C and C++ a longer
  // receiver is its chain, segments joined by '\x1f': a root (a name, `this`, `@type` for a local
  // of that declared type, or a call such as `shared_from_this()`), then each step `.m` or `->m`;
  // a root or a step is followed by `()` when called and `[]` when subscripted (`_p\x1f.keepers[]`
  // for `_p.keepers[0]->name`). A chain of one plain root is recorded as above.
  member,
  pointed,  // `x->name`: via as for member
  typed,    // `x.name` or `x->name`, x a local or parameter: via is the type the access reaches
  unknown   // on an expression, or in an initialiser that names no type: nothing to resolve by
};

struct Occurrence {
  std::string name;
  std::uint32_t line = 0;
  std::int32_t enclosing = -1;  // index of the innermost enclosing symbol, or -1
  OccurrenceRole role = OccurrenceRole::reference;
  OccurrenceForm form = OccurrenceForm::bare;
  std::string via = {};  // what the name was reached through, by its form; else empty
};

// A term of a file's text, for search by words: the definition it belongs to (an index into the
// file's symbols, or -1 for the text outside every definition) and its weighted count there.
struct TermCount {
  std::string term;
  std::int32_t symbol = -1;
  std::uint32_t count = 0;
};

// An edge from this file: an include or import of `target` (a path or module as written), or a
// type in this file (`from`, a symbol index) naming a base or an implemented interface.
struct Relation {
  RelationKind kind = RelationKind::include;
  std::string target;
  std::int32_t from = -1;
  std::uint32_t line = 0;
};

// Everything parsed out of one file.
struct Structure {
  std::vector<Symbol> symbols;
  std::vector<Occurrence> occurrences;
  std::vector<Relation> relations;
};

std::string_view language_name(Language language);
Language language_from_name(std::string_view name);
std::string_view symbol_kind_name(SymbolKind kind);
bool symbol_kind_from_name(std::string_view name, SymbolKind& out);
// A type-like symbol: one whose members are qualified by its name.
bool is_scope(SymbolKind kind);

}  // namespace argus::core
