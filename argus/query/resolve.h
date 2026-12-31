//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Whose a use of a name is. A use is judged against the definitions sharing one qualified name by
// what was written: the type of its receiver, its qualifier, the definition it stands in, and the
// files its file includes or imports. Where those decide, the use is resolved or ruled out; where
// they cannot, it is matched by name only. Nothing here is a compiler: no overloads, no templates,
// no argument-dependent lookup, and an include is resolved by its path alone.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "argus/core/model.h"
#include "argus/query/find.h"
#include "argus/store/store.h"

namespace argus::query {

// Ascending, so the best of several judgements is the greatest. `related` is a use through a base
// of the target's type: it reaches the target only where the call is dispatched to an override,
// which the text does not say.
enum class Sure : std::uint8_t { ruled_out = 0, by_name, related, resolved };

// Whether a name written in one language may be bound to a definition written in the other: C
// and C++ are one family, and so are JavaScript and TypeScript.
bool one_family(core::Language a, core::Language b);

// A scope without the parts an anonymous namespace adds: what is in one is reached from around it.
std::string clean(std::string_view scope);

// `a` is `b`, or ends with it after a separator (`::` or `.`).
bool ends_scoped(std::string_view a, std::string_view b);

// The live definitions of exactly `name`, those whose qualified name ends with `target` when it
// is scoped, in path then line order.
std::vector<Definition> definitions_of(const store::Snapshot& snapshot, std::string_view name, std::string_view target);

// The definitions sharing one qualified name: a declaration and its definition, say.
struct Candidate {
  std::string_view qualified;
  std::string scope;                              // the qualified name less the name, without anonymous parts
  bool member = false;                            // reached through an object or its type, never bare from outside
  const store::Snapshot::Located* own = nullptr;  // the one file that can name it, where no other can
  std::vector<Definition> definitions;            // in path then line order
};

// How many overloads a candidate's callable definitions are: those whose parameter types, as
// their signatures write them, differ. A declaration and its definition are one, whatever their
// parameters are named or defaulted to. Zero for a candidate that is no callable.
std::size_t overloads(const Candidate& candidate);

// One place for each overload: in `first` if it has one, else in a source file ahead of a header,
// so that a definition is named ahead of its declaration; in that order, then path and line.
std::vector<const Definition*> overload_places(const Candidate& candidate, const store::Snapshot::Located* first);

// Every candidate for one name. `ending` and `unreached` are the resolver's notes.
struct Candidates {
  std::vector<Candidate> all;
  std::map<std::string, std::vector<std::size_t>, std::less<>> ending;  // by a scope's tail, those whose scope ends with it
  bool unreached = false;                                               // the include graph was asked more than it keeps
};

struct Use {
  const store::Snapshot::Located* file = nullptr;
  std::uint32_t line = 0;
  core::OccurrenceForm form = core::OccurrenceForm::bare;
  std::string_view via;
  bool call = false;  // a call, which only something that can be called is matched to by name
};

// Reads the snapshot it is given and keeps what it worked out, for the length of one query. Not
// thread safe; no waits.
class Resolver {
 public:
  explicit Resolver(const store::Snapshot& snapshot) : _snapshot(snapshot) {}

  Candidates candidates(std::string_view name);

  // How surely `use`, a use of the candidates' name, is a use of `set.all[which]`.
  Sure judge(const Use& use, Candidates& set, std::size_t which);

  // The file's definitions, as SegmentReader::file_symbols gives them.
  const std::vector<core::Symbol>& symbols(const store::Snapshot::Located* file);

  // Whether a qualified name is a type's, and whether one type has another above it, directly or
  // not, by the bases the index holds.
  bool is_type(std::string_view qualified);
  bool derives(std::string_view derived, std::string_view base);

 private:
  // Where a use stands: the scope it is written in, and the type it is within, if any.
  struct Place {
    std::string in;
    std::string type;
    const store::Snapshot::Located* file = nullptr;  // the use's
  };
  struct Edge {
    std::string from;  // the deriving type, qualified
    std::string base;  // as written, less template arguments
  };
  struct Graph {
    std::unordered_map<const store::Snapshot::Located*, std::uint32_t> ids;
    std::vector<std::vector<std::uint32_t>> included_by;
  };

  const std::vector<Definition>& named(std::string_view name);
  bool module_own(const Definition& d);
  const std::vector<std::string>& ancestors(std::string_view type);
  Place place(const Use& use);
  const std::vector<std::size_t>& ending(Candidates& set, std::string_view tail);
  // With no `arrow`, the type as declared rather than the type an access reaches.
  std::string receiver_type(std::string_view receiver, std::optional<bool> arrow, const Place& at, core::Language language);
  // The declared type of member `name` of `type`: a field's type or a method's return type.
  std::string member_type(std::string_view type, std::string_view name, core::Language language, const store::Snapshot::Located* own = nullptr);
  // The return type every function named `name` declares alike.
  std::string function_type(std::string_view name, core::Language language);
  // The declared type a receiver chain (core/model.h) holds; empty where it cannot be followed.
  std::string chain_type(std::string_view chain, const Place& at, core::Language language);

  Sure through(std::string_view type, const Use& use, Candidates& set, std::size_t which, bool followed);
  Sure scoped(std::string_view qualifier, const Use& use, Candidates& set, std::size_t which);
  Sure bare(const Use& use, Candidates& set, std::size_t which);
  Sure judge_form(const Use& use, Candidates& set, std::size_t which);
  Sure inherited(std::string_view type, Candidates& set, std::size_t which);
  Sure by_reach(const Use& use, Candidates& set, std::size_t which, const std::vector<std::size_t>& rivals);

  void build_graph();
  std::optional<bool> reaches(const store::Snapshot::Located* from, const store::Snapshot::Located* to);
  std::optional<bool> reaches_any(const Use& use, Candidates& set, std::size_t which);

  const store::Snapshot& _snapshot;
  std::map<const store::Snapshot::Located*, std::vector<core::Symbol>> _symbols;
  std::map<std::string, std::vector<Definition>, std::less<>> _named;
  std::map<std::string, bool, std::less<>> _types;
  // Whether a file exports anything, and the declarations it exports by a statement of their own.
  struct Module {
    bool exports = false;
    std::vector<std::string> named;
  };
  std::map<const store::Snapshot::Located*, Module> _modules;
  std::map<std::string, std::vector<std::string>, std::less<>> _ancestors;
  std::optional<std::unordered_map<std::string, std::vector<Edge>>> _bases;
  std::optional<Graph> _graph;
  std::map<std::uint32_t, std::vector<bool>> _reaching;  // by a file, the files that reach it
};

// The uses of a name in one file, each judged against the targets and given the best of their
// judgements: the lines resolved, through a base, and matched by name only, a line once for each
// use it holds.
struct JudgedFile {
  const store::Snapshot::Located* file = nullptr;
  std::vector<std::uint32_t> lines[3];
  std::vector<std::size_t> owners;  // beside lines[0]: the target each resolved use resolves to
};

struct Judged {
  std::map<std::string_view, JudgedFile> files;  // by path
  std::size_t left_out = 0;                      // uses of other definitions of the name
};

// The answer to a scoped name (`Session::close`) whose scope the index defines as a type without
// that member: `no definition named Session::close; net::Session  (net/session.h:2) has 2
// members: Session, open`. Empty when the scope is no type the index holds, so that the name's
// uses are matched by name.
std::string scoped_miss(const store::Snapshot& snapshot, Resolver& resolver, std::string_view target, std::string_view name);

// How a count of uses left out reads: `2 calls to other `open`s left out` when the name has other
// definitions, `1 call to something else named `open` left out` when it has none, since then
// what the rules ruled out lies outside the index or is a local.
std::string left_out_text(std::size_t n, bool calls, std::string_view name, bool others);

// Every live use of `name`, or only its calls, in the files passing `paths` (as GrepRequest's),
// judged against `set.all[t]` for each t of `targets`. With no target every use is by name; with
// more than a query will judge, the locals are left out and the rest are by name.
Judged judged_uses(const store::Snapshot& snapshot, Resolver& resolver, Candidates& set, const std::vector<std::size_t>& targets, std::string_view name,
                   bool calls_only, const std::vector<std::string>& paths);

}  // namespace argus::query
