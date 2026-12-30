//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#include "argus/store/segment.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <limits>
#include <map>
#include <optional>

#include "argus/core/text.h"
#include "argus/text/trigram.h"

static_assert(std::endian::native == std::endian::little, "the store's format is little-endian, as both targets are");

namespace argus::store {

namespace {

constexpr std::string_view kMagic = "ARGUSIDX";
constexpr std::size_t kHeader = 24;
constexpr std::size_t kTableEntry = 24;
constexpr std::size_t kFileRecord = 48;
constexpr std::size_t kTrigramEntry = 12;
constexpr std::size_t kSymbolRecord = 52;
constexpr std::size_t kReferenceEntry = 16;
constexpr std::size_t kRelationRecord = 24;
constexpr std::size_t kViaEntry = 8;
constexpr std::size_t kTermEntry = 16;
// Where a file's own text sorts among its definitions' documents: after them all.
constexpr std::int64_t kOwnText = std::numeric_limits<std::int64_t>::max();
constexpr std::uint32_t kNone = 0xffffffffu;
constexpr std::uint32_t kMaxSections = 64;

template <typename T>
void put(std::string& out, T value) {
  char bytes[sizeof(T)];
  std::memcpy(bytes, &value, sizeof(T));
  out.append(bytes, sizeof(T));
}

template <typename T>
T get(std::string_view bytes, std::size_t at) {
  T value;
  std::memcpy(&value, bytes.data() + at, sizeof(T));
  return value;
}

char fold(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

// Compares with ASCII case folded: negative, zero or positive.
int folded_compare(std::string_view a, std::string_view b) {
  const std::size_t n = std::min(a.size(), b.size());
  for (std::size_t i = 0; i < n; ++i) {
    const char x = fold(a[i]);
    const char y = fold(b[i]);
    if (x != y) return static_cast<unsigned char>(x) < static_cast<unsigned char>(y) ? -1 : 1;
  }
  return a.size() == b.size() ? 0 : (a.size() < b.size() ? -1 : 1);
}

void put_varint(std::string& out, std::uint64_t value) {
  while (value >= 0x80) {
    out += static_cast<char>((value & 0x7f) | 0x80);
    value >>= 7;
  }
  out += static_cast<char>(value);
}

// A varint from bytes[at, end), at moved past it; nothing if it runs out or overflows 64 bits.
std::optional<std::uint64_t> get_varint(std::string_view bytes, std::size_t& at, std::size_t end) {
  std::uint64_t value = 0;
  for (unsigned shift = 0; shift < 64 && at < end; shift += 7) {
    const auto byte = static_cast<unsigned char>(bytes[at++]);
    value |= std::uint64_t{byte & 0x7fu} << shift;
    if ((byte & 0x80) == 0) return value;
  }
  return std::nullopt;
}

// Name order: ASCII case folded, then exact.
bool name_before(std::string_view a, std::string_view b) {
  const int c = folded_compare(a, b);
  return c != 0 ? c < 0 : a < b;
}

// A form that is reached through something, and so is stored with a via.
bool has_via(core::OccurrenceForm form) {
  return form == core::OccurrenceForm::qualified || form == core::OccurrenceForm::member || form == core::OccurrenceForm::pointed ||
         form == core::OccurrenceForm::typed;
}

bool valid_span(core::Span span) { return span.first_line >= 1 && span.first_line <= span.last_line; }

// What the reader accepts: every symbol named, with a span in order and a parent before it; one
// that is not is dropped, its children given its parent. `own` gives each symbol's new index, or
// -1 for one dropped.
std::vector<core::Symbol> sound(std::vector<core::Symbol> symbols, std::vector<std::int32_t>& own) {
  std::vector<std::int32_t> kept(symbols.size(), -1);
  own.assign(symbols.size(), -1);
  std::vector<core::Symbol> out;
  out.reserve(symbols.size());
  for (std::size_t i = 0; i < symbols.size(); ++i) {
    core::Symbol& s = symbols[i];
    const bool parent_before = s.parent >= 0 && static_cast<std::size_t>(s.parent) < i;
    const std::int32_t parent = parent_before ? kept[static_cast<std::size_t>(s.parent)] : -1;
    if (s.name.empty() || s.qualified.empty() || !valid_span(s.span)) {
      kept[i] = parent;
      continue;
    }
    if (!valid_span(s.doc)) s.doc = {};
    s.parent = parent;
    kept[i] = static_cast<std::int32_t>(out.size());
    own[i] = kept[i];
    out.push_back(std::move(s));
  }
  return out;
}

}  // namespace

void SegmentWriter::add_file(const FileRecord& file, std::vector<std::uint32_t> trigrams, std::vector<core::Symbol> symbols,
                             const std::vector<core::Occurrence>& occurrences, const std::vector<core::Relation>& relations,
                             const std::vector<core::TermCount>& terms) {
  std::vector<std::int32_t> own;
  Owned owned{std::string(file.path), file, std::move(trigrams), sound(std::move(symbols), own), {}, {}, {}, {}, {}};
  // By term, then the file's own text after its definitions, as their documents will lie.
  std::map<std::pair<std::string_view, std::int64_t>, std::uint64_t> counted;
  const auto document = [&](std::int32_t symbol) -> std::int64_t {
    if (symbol < 0 || static_cast<std::size_t>(symbol) >= own.size() || own[static_cast<std::size_t>(symbol)] < 0) return kOwnText;
    return own[static_cast<std::size_t>(symbol)];
  };
  for (const core::TermCount& t : terms) {
    if (t.term.empty() || t.count == 0) continue;
    counted[{t.term, document(t.symbol)}] += t.count;
  }
  owned.terms.reserve(counted.size());
  for (const auto& [key, count] : counted) {
    const std::int32_t symbol = key.second == kOwnText ? -1 : static_cast<std::int32_t>(key.second);
    owned.terms.push_back(core::TermCount{std::string(key.first), symbol, static_cast<std::uint32_t>(std::min<std::uint64_t>(count, 0xffffffffu))});
  }
  for (const core::Relation& r : relations) {
    if (r.target.empty() || r.line == 0) continue;
    core::Relation kept = r;
    if (r.from >= 0) {
      if (static_cast<std::size_t>(r.from) >= own.size() || own[static_cast<std::size_t>(r.from)] < 0) continue;
      kept.from = own[static_cast<std::size_t>(r.from)];
    } else {
      kept.from = -1;
    }
    owned.relations.push_back(std::move(kept));
  }
  std::stable_sort(owned.relations.begin(), owned.relations.end(), [](const core::Relation& a, const core::Relation& b) { return a.line < b.line; });
  std::unordered_map<std::string_view, std::uint32_t> index;
  std::unordered_map<std::string_view, std::uint32_t> via_index;
  for (const core::Occurrence& o : occurrences) {
    if (o.role == core::OccurrenceRole::definition || o.name.empty() || o.line == 0 || o.line > 0x7fffffffu) continue;
    if (o.form > core::OccurrenceForm::unknown) continue;
    auto [it, fresh] = index.emplace(o.name, static_cast<std::uint32_t>(owned.names.size()));
    if (fresh) owned.names.push_back(o.name);
    Use use{it->second, o.line, 0, o.role, o.form};
    if (has_via(o.form)) {
      if (o.via.empty()) {
        use.form = core::OccurrenceForm::unknown;
      } else {
        auto [via, added] = via_index.emplace(o.via, static_cast<std::uint32_t>(owned.vias.size()));
        if (added) owned.vias.push_back(o.via);
        use.via = via->second;
      }
    }
    owned.uses.push_back(use);
  }
  const auto it = _by_path.find(owned.path);
  if (it != _by_path.end()) {
    _files[it->second] = std::move(owned);
    return;
  }
  _by_path.emplace(owned.path, _files.size());
  _files.push_back(std::move(owned));
}

std::string SegmentWriter::finish() const {
  std::vector<const Owned*> sorted;
  sorted.reserve(_files.size());
  for (const auto& f : _files) sorted.push_back(&f);
  std::sort(sorted.begin(), sorted.end(), [](const Owned* a, const Owned* b) { return a->path < b->path; });

  std::string strings;
  std::string files;
  for (const Owned* f : sorted) {
    put<std::uint32_t>(files, static_cast<std::uint32_t>(strings.size()));
    put<std::uint32_t>(files, static_cast<std::uint32_t>(f->path.size()));
    strings += f->path;
    put<std::uint64_t>(files, f->record.size);
    put<std::int64_t>(files, f->record.mtime_ns);
    put<std::uint64_t>(files, f->record.inode);
    put<std::uint64_t>(files, f->record.hash);
    put<std::uint8_t>(files, static_cast<std::uint8_t>(f->record.kind));
    put<std::uint8_t>(files, static_cast<std::uint8_t>(f->record.language));
    files.append(6, '\0');
  }

  // Invert the files' trigrams; files are visited in table order, so each run is ascending.
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> runs;
  for (std::size_t i = 0; i < sorted.size(); ++i) {
    for (const std::uint32_t t : sorted[i]->trigrams) runs[t].push_back(static_cast<std::uint32_t>(i));
  }
  std::vector<std::uint32_t> order;
  order.reserve(runs.size());
  for (const auto& [t, run] : runs) order.push_back(t);
  std::sort(order.begin(), order.end());
  std::string trigrams;
  std::string postings;
  std::uint32_t first = 0;
  for (const std::uint32_t t : order) {
    const auto& run = runs[t];
    put<std::uint32_t>(trigrams, t);
    put<std::uint32_t>(trigrams, first);
    put<std::uint32_t>(trigrams, static_cast<std::uint32_t>(run.size()));
    for (const std::uint32_t f : run) put<std::uint32_t>(postings, f);
    first += static_cast<std::uint32_t>(run.size());
  }

  // A name that ends its qualified name is stored once, as that name's tail.
  std::string symbols;
  std::vector<std::string_view> name_of;
  std::uint32_t base = 0;
  for (std::size_t i = 0; i < sorted.size(); ++i) {
    for (const core::Symbol& sym : sorted[i]->symbols) {
      put<std::uint32_t>(symbols, static_cast<std::uint32_t>(i));
      put<std::uint32_t>(symbols, sym.parent < 0 ? kNone : base + static_cast<std::uint32_t>(sym.parent));
      const auto qualified = static_cast<std::uint32_t>(strings.size());
      strings += sym.qualified;
      if (sym.qualified.ends_with(sym.name)) {
        put<std::uint32_t>(symbols, qualified + static_cast<std::uint32_t>(sym.qualified.size() - sym.name.size()));
      } else {
        put<std::uint32_t>(symbols, static_cast<std::uint32_t>(strings.size()));
        strings += sym.name;
      }
      put<std::uint32_t>(symbols, static_cast<std::uint32_t>(sym.name.size()));
      put<std::uint32_t>(symbols, qualified);
      put<std::uint32_t>(symbols, static_cast<std::uint32_t>(sym.qualified.size()));
      put<std::uint32_t>(symbols, static_cast<std::uint32_t>(strings.size()));
      put<std::uint32_t>(symbols, static_cast<std::uint32_t>(sym.signature.size()));
      strings += sym.signature;
      put<std::uint32_t>(symbols, sym.span.first_line);
      put<std::uint32_t>(symbols, sym.span.last_line);
      put<std::uint32_t>(symbols, sym.doc.first_line);
      put<std::uint32_t>(symbols, sym.doc.last_line);
      put<std::uint8_t>(symbols, static_cast<std::uint8_t>(sym.kind));
      symbols.append(3, '\0');
      name_of.push_back(sym.name);
    }
    base += static_cast<std::uint32_t>(sorted[i]->symbols.size());
  }
  std::vector<std::uint32_t> by_name(name_of.size());
  for (std::size_t i = 0; i < by_name.size(); ++i) by_name[i] = static_cast<std::uint32_t>(i);
  std::sort(by_name.begin(), by_name.end(), [&](std::uint32_t a, std::uint32_t b) {
    const int c = folded_compare(name_of[a], name_of[b]);
    if (c != 0) return c < 0;
    if (name_of[a] != name_of[b]) return name_of[a] < name_of[b];
    return a < b;
  });
  std::string names;
  for (const std::uint32_t i : by_name) put<std::uint32_t>(names, i);

  // The distinct vias, in byte order.
  std::vector<std::string_view> via_list;
  for (const Owned* f : sorted) via_list.insert(via_list.end(), f->vias.begin(), f->vias.end());
  std::sort(via_list.begin(), via_list.end());
  via_list.erase(std::unique(via_list.begin(), via_list.end()), via_list.end());
  std::string vias;
  std::unordered_map<std::string_view, std::uint32_t> via_at;
  for (const std::string_view via : via_list) {
    via_at.emplace(via, static_cast<std::uint32_t>(via_at.size()));
    put<std::uint32_t>(vias, static_cast<std::uint32_t>(strings.size()));
    put<std::uint32_t>(vias, static_cast<std::uint32_t>(via.size()));
    strings += via;
  }

  // Each name's uses across the files, in table order, then sorted within the file by line, role,
  // form and via: file, line, the low bits (call, then form above it), via.
  using Placed = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>;
  std::unordered_map<std::string_view, std::vector<Placed>> uses;
  for (std::size_t i = 0; i < sorted.size(); ++i) {
    for (const Use& use : sorted[i]->uses) {
      const std::uint32_t call = use.role == core::OccurrenceRole::call ? 1u : 0u;
      const std::uint32_t via = has_via(use.form) ? via_at.at(sorted[i]->vias[use.via]) : 0u;
      uses[sorted[i]->names[use.name]].emplace_back(static_cast<std::uint32_t>(i), use.line, (call << 3) | static_cast<std::uint32_t>(use.form), via);
    }
  }
  std::vector<std::string_view> referenced;
  referenced.reserve(uses.size());
  for (const auto& [name, list] : uses) referenced.push_back(name);
  std::sort(referenced.begin(), referenced.end(), name_before);
  std::string references;
  std::string reference_runs;
  for (const std::string_view name : referenced) {
    auto& list = uses[name];
    std::sort(list.begin(), list.end());
    put<std::uint32_t>(references, static_cast<std::uint32_t>(strings.size()));
    put<std::uint32_t>(references, static_cast<std::uint32_t>(name.size()));
    put<std::uint32_t>(references, static_cast<std::uint32_t>(reference_runs.size()));
    put<std::uint32_t>(references, static_cast<std::uint32_t>(list.size()));
    strings += name;
    std::uint32_t file = 0;
    std::uint32_t line = 0;
    for (const auto& [f, at, bits, via] : list) {
      if (f != file) line = 0;
      const std::uint32_t form = bits & 7u;
      put_varint(reference_runs, f - file);
      put_varint(reference_runs, (std::uint64_t{at - line} << 4) | (form << 1) | (bits >> 3));
      if (has_via(static_cast<core::OccurrenceForm>(form))) put_varint(reference_runs, via);
      file = f;
      line = at;
    }
  }

  std::string relations;
  base = 0;
  for (std::size_t i = 0; i < sorted.size(); ++i) {
    for (const core::Relation& r : sorted[i]->relations) {
      put<std::uint32_t>(relations, static_cast<std::uint32_t>(i));
      put<std::uint32_t>(relations, r.from < 0 ? kNone : base + static_cast<std::uint32_t>(r.from));
      put<std::uint32_t>(relations, static_cast<std::uint32_t>(strings.size()));
      put<std::uint32_t>(relations, static_cast<std::uint32_t>(r.target.size()));
      strings += r.target;
      put<std::uint32_t>(relations, r.line);
      put<std::uint8_t>(relations, static_cast<std::uint8_t>(r.kind));
      relations.append(3, '\0');
    }
    base += static_cast<std::uint32_t>(sorted[i]->symbols.size());
  }

  // Each term's postings across the files: a definition's document is its symbol's index, the
  // file's own text the symbol count plus the file's index.
  const auto symbol_total = base;
  std::vector<std::uint64_t> length(std::size_t{symbol_total} + sorted.size(), 0);
  std::unordered_map<std::string_view, std::vector<std::pair<std::uint32_t, std::uint32_t>>> postings_of;
  base = 0;
  for (std::size_t i = 0; i < sorted.size(); ++i) {
    for (const core::TermCount& t : sorted[i]->terms) {
      const std::uint32_t document = t.symbol < 0 ? symbol_total + static_cast<std::uint32_t>(i) : base + static_cast<std::uint32_t>(t.symbol);
      postings_of[t.term].emplace_back(document, t.count);
      length[document] += t.count;
    }
    base += static_cast<std::uint32_t>(sorted[i]->symbols.size());
  }
  std::vector<std::string_view> term_order;
  term_order.reserve(postings_of.size());
  for (const auto& [term, list] : postings_of) term_order.push_back(term);
  std::sort(term_order.begin(), term_order.end());
  std::string term_table;
  std::string term_runs;
  for (const std::string_view term : term_order) {
    auto& list = postings_of[term];
    std::sort(list.begin(), list.end());
    put<std::uint32_t>(term_table, static_cast<std::uint32_t>(strings.size()));
    put<std::uint32_t>(term_table, static_cast<std::uint32_t>(term.size()));
    put<std::uint32_t>(term_table, static_cast<std::uint32_t>(term_runs.size()));
    put<std::uint32_t>(term_table, static_cast<std::uint32_t>(list.size()));
    strings += term;
    std::uint32_t previous = 0;
    for (const auto& [document, count] : list) {
      put_varint(term_runs, document - previous);
      put_varint(term_runs, count);
      previous = document;
    }
  }
  std::string lengths;
  for (const std::uint64_t n : length) put<std::uint32_t>(lengths, static_cast<std::uint32_t>(std::min<std::uint64_t>(n, 0xffffffffu)));

  const std::pair<Section, const std::string*> sections[] = {
      {Section::strings, &strings},     {Section::files, &files}, {Section::trigrams, &trigrams},     {Section::postings, &postings},
      {Section::symbols, &symbols},     {Section::names, &names}, {Section::references, &references}, {Section::runs, &reference_runs},
      {Section::relations, &relations}, {Section::vias, &vias},   {Section::terms, &term_table},      {Section::term_runs, &term_runs},
      {Section::lengths, &lengths}};
  std::string body;
  std::uint64_t offset = kHeader + kTableEntry * std::size(sections);
  for (const auto& [id, bytes] : sections) {
    put<std::uint32_t>(body, static_cast<std::uint32_t>(id));
    put<std::uint32_t>(body, 0);
    put<std::uint64_t>(body, offset);
    put<std::uint64_t>(body, bytes->size());
    offset += bytes->size();
  }
  for (const auto& [id, bytes] : sections) body += *bytes;

  std::string out(kMagic);
  put<std::uint32_t>(out, segment_version);
  put<std::uint32_t>(out, static_cast<std::uint32_t>(std::size(sections)));
  put<std::uint64_t>(out, core::content_hash(body));
  out += body;
  return out;
}

std::optional<SegmentReader> SegmentReader::parse(std::string_view bytes, std::string& error) {
  if (bytes.size() < kHeader || bytes.substr(0, kMagic.size()) != kMagic) {
    error = "not a segment";
    return std::nullopt;
  }
  const auto version = get<std::uint32_t>(bytes, 8);
  if (version != segment_version) {
    error = "segment version " + std::to_string(version) + ", not " + std::to_string(segment_version);
    return std::nullopt;
  }
  const auto count = get<std::uint32_t>(bytes, 12);
  if (count > kMaxSections || bytes.size() < kHeader + std::size_t{count} * kTableEntry) {
    error = "section table out of bounds";
    return std::nullopt;
  }
  if (get<std::uint64_t>(bytes, 16) != core::content_hash(bytes.substr(kHeader))) {
    error = "checksum does not match";
    return std::nullopt;
  }
  SegmentReader reader;
  std::uint32_t present = 0;
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::size_t at = kHeader + std::size_t{i} * kTableEntry;
    const auto id = get<std::uint32_t>(bytes, at);
    const auto offset = get<std::uint64_t>(bytes, at + 8);
    const auto length = get<std::uint64_t>(bytes, at + 16);
    if (offset > bytes.size() || length > bytes.size() - offset) {
      error = "section " + std::to_string(id) + " out of bounds";
      return std::nullopt;
    }
    const std::string_view section = bytes.substr(offset, length);
    if (id == static_cast<std::uint32_t>(Section::strings)) reader._strings = section;
    if (id > 0 && id <= kSections) {
      if ((present & (1u << id)) != 0) {
        error = "section " + std::to_string(id) + " appears twice";
        return std::nullopt;
      }
      present |= 1u << id;
    }
    if (id == static_cast<std::uint32_t>(Section::files)) reader._files = section;
    if (id == static_cast<std::uint32_t>(Section::trigrams)) reader._trigrams = section;
    if (id == static_cast<std::uint32_t>(Section::postings)) reader._postings = section;
    if (id == static_cast<std::uint32_t>(Section::symbols)) reader._symbols = section;
    if (id == static_cast<std::uint32_t>(Section::names)) reader._names = section;
    if (id == static_cast<std::uint32_t>(Section::references)) reader._references = section;
    if (id == static_cast<std::uint32_t>(Section::runs)) reader._runs = section;
    if (id == static_cast<std::uint32_t>(Section::relations)) reader._relations = section;
    if (id == static_cast<std::uint32_t>(Section::vias)) reader._vias = section;
    if (id == static_cast<std::uint32_t>(Section::terms)) reader._terms = section;
    if (id == static_cast<std::uint32_t>(Section::term_runs)) reader._term_runs = section;
    if (id == static_cast<std::uint32_t>(Section::lengths)) reader._lengths = section;
  }
  for (std::uint32_t id = 1; id <= kSections; ++id) {
    if ((present & (1u << id)) == 0) {
      error = "section " + std::to_string(id) + " is missing";
      return std::nullopt;
    }
  }
  if (reader._files.size() % kFileRecord != 0) {
    error = "file table is not whole records";
    return std::nullopt;
  }
  reader._file_count = reader._files.size() / kFileRecord;
  std::string_view previous;
  for (std::size_t i = 0; i < reader._file_count; ++i) {
    const std::size_t at = i * kFileRecord;
    const auto offset = get<std::uint32_t>(reader._files, at);
    const auto length = get<std::uint32_t>(reader._files, at + 4);
    if (length == 0 || offset > reader._strings.size() || length > reader._strings.size() - offset) {
      error = "file " + std::to_string(i) + " has its path out of bounds";
      return std::nullopt;
    }
    const auto kind = get<std::uint8_t>(reader._files, at + 40);
    const auto language = get<std::uint8_t>(reader._files, at + 41);
    if (kind > static_cast<std::uint8_t>(core::FileKind::deleted) || language > static_cast<std::uint8_t>(core::Language::yaml)) {
      error = "file " + std::to_string(i) + " has an unknown kind or language";
      return std::nullopt;
    }
    const std::string_view path = reader._strings.substr(offset, length);
    if (i > 0 && !(previous < path)) {
      error = "file table is not sorted";
      return std::nullopt;
    }
    previous = path;
  }
  if (reader._trigrams.size() % kTrigramEntry != 0 || reader._postings.size() % 4 != 0) {
    error = "trigram table or postings are not whole entries";
    return std::nullopt;
  }
  reader._trigram_count = reader._trigrams.size() / kTrigramEntry;
  const std::uint64_t posting_count = reader._postings.size() / 4;
  for (std::size_t i = 0; i < reader._trigram_count; ++i) {
    const std::uint32_t t = reader.entry(i, 0);
    const std::uint64_t first = reader.entry(i, 1);
    const std::uint64_t n = reader.entry(i, 2);
    if (t >= text::trigram_limit || (i > 0 && t <= reader.entry(i - 1, 0))) {
      error = "trigram table is not ascending";
      return std::nullopt;
    }
    if (n == 0 || first > posting_count || n > posting_count - first) {
      error = "trigram " + std::to_string(i) + " has its postings out of bounds";
      return std::nullopt;
    }
  }
  if (!reader.check_symbols(error) || !reader.check_references(error) || !reader.check_relations(error) || !reader.check_vias(error) ||
      !reader.check_terms(error))
    return std::nullopt;
  return reader;
}

bool SegmentReader::check_symbols(std::string& error) {
  if (_symbols.size() % kSymbolRecord != 0) {
    error = "symbol table is not whole records";
    return false;
  }
  _symbol_count = _symbols.size() / kSymbolRecord;
  const auto in_strings = [&](std::uint32_t offset, std::uint32_t length) { return offset <= _strings.size() && length <= _strings.size() - offset; };
  for (std::size_t i = 0; i < _symbol_count; ++i) {
    const std::string at = "symbol " + std::to_string(i);
    const std::uint32_t file = symbol_field(i, 0);
    if (file >= _file_count || (i > 0 && file < symbol_field(i - 1, 0))) {
      error = at + " names no file, or is out of file order";
      return false;
    }
    for (const std::size_t offset : {8u, 16u, 24u}) {
      const std::uint32_t length = symbol_field(i, offset + 4);
      if (!in_strings(symbol_field(i, offset), length) || (length == 0 && offset != 24)) {
        error = at + " has a string out of bounds";
        return false;
      }
    }
    if (get<std::uint8_t>(_symbols, i * kSymbolRecord + 48) > static_cast<std::uint8_t>(core::SymbolKind::alias)) {
      error = at + " has an unknown kind";
      return false;
    }
    const core::Span span{symbol_field(i, 32), symbol_field(i, 36)};
    const core::Span doc{symbol_field(i, 40), symbol_field(i, 44)};
    if (!valid_span(span) || !(valid_span(doc) || (doc.first_line == 0 && doc.last_line == 0))) {
      error = at + " has a span out of order";
      return false;
    }
    const std::uint32_t parent = symbol_field(i, 4);
    if (parent != kNone && (parent >= i || symbol_field(parent, 0) != file)) {
      error = at + " has a parent out of order";
      return false;
    }
  }
  bool whole = _names.size() % 4 == 0 && _names.size() / 4 == _symbol_count;
  std::vector<bool> seen(whole ? _symbol_count : 0, false);
  for (std::size_t k = 0; whole && k < _symbol_count; ++k) {
    const std::uint32_t i = get<std::uint32_t>(_names, k * 4);
    whole = i < _symbol_count && !seen[i];
    if (whole) seen[i] = true;
  }
  if (!whole) {
    error = "name table does not name every symbol once";
    return false;
  }
  return true;
}

std::uint32_t SegmentReader::symbol_field(std::size_t index, std::size_t offset) const { return get<std::uint32_t>(_symbols, index * kSymbolRecord + offset); }

std::string_view SegmentReader::symbol_string(std::size_t index, std::size_t offset) const {
  return _strings.substr(symbol_field(index, offset), symbol_field(index, offset + 4));
}

SymbolRecord SegmentReader::symbol(std::size_t index) const {
  SymbolRecord s;
  s.file = symbol_field(index, 0);
  const std::uint32_t parent = symbol_field(index, 4);
  s.parent = parent == kNone ? -1 : std::int64_t{parent};
  s.name = symbol_string(index, 8);
  s.qualified = symbol_string(index, 16);
  s.signature = symbol_string(index, 24);
  s.span = {symbol_field(index, 32), symbol_field(index, 36)};
  s.doc = {symbol_field(index, 40), symbol_field(index, 44)};
  s.kind = static_cast<core::SymbolKind>(get<std::uint8_t>(_symbols, index * kSymbolRecord + 48));
  return s;
}

std::pair<std::size_t, std::size_t> SegmentReader::symbols_of(std::size_t file) const {
  const auto bound = [&](std::size_t f) {
    std::size_t lo = 0;
    std::size_t hi = _symbol_count;
    while (lo < hi) {
      const std::size_t mid = lo + (hi - lo) / 2;
      if (symbol_field(mid, 0) < f) {
        lo = mid + 1;
      } else {
        hi = mid;
      }
    }
    return lo;
  };
  return {bound(file), bound(file + 1)};
}

std::vector<core::Symbol> SegmentReader::file_symbols(std::size_t file) const {
  const auto [first, last] = symbols_of(file);
  std::vector<core::Symbol> out;
  out.reserve(last - first);
  for (std::size_t i = first; i < last; ++i) {
    const SymbolRecord r = symbol(i);
    core::Symbol s;
    s.name = r.name;
    s.qualified = r.qualified;
    s.signature = r.signature;
    s.kind = r.kind;
    s.span = r.span;
    s.doc = r.doc;
    s.parent = r.parent < 0 ? -1 : static_cast<std::int32_t>(static_cast<std::size_t>(r.parent) - first);
    out.push_back(std::move(s));
  }
  return out;
}

std::string_view SegmentReader::name_at(std::size_t position) const { return symbol_string(get<std::uint32_t>(_names, position * 4), 8); }

std::vector<std::uint32_t> SegmentReader::named(std::string_view name, bool prefix) const {
  std::size_t lo = 0;
  std::size_t hi = _symbol_count;
  while (lo < hi) {
    const std::size_t mid = lo + (hi - lo) / 2;
    if (folded_compare(name_at(mid), name) < 0) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  std::vector<std::uint32_t> out;
  for (std::size_t k = lo; k < _symbol_count; ++k) {
    const std::string_view candidate = name_at(k);
    const bool match =
        prefix ? candidate.size() >= name.size() && folded_compare(candidate.substr(0, name.size()), name) == 0 : folded_compare(candidate, name) == 0;
    if (!match) break;
    out.push_back(get<std::uint32_t>(_names, k * 4));
  }
  return out;
}

bool SegmentReader::check_references(std::string& error) {
  if (_references.size() % kReferenceEntry != 0) {
    error = "reference table is not whole entries";
    return false;
  }
  _reference_count = _references.size() / kReferenceEntry;
  for (std::size_t k = 0; k < _reference_count; ++k) {
    const std::string at = "reference name " + std::to_string(k);
    const std::uint32_t offset = reference_field(k, 0);
    const std::uint32_t length = reference_field(k, 1);
    if (length == 0 || offset > _strings.size() || length > _strings.size() - offset) {
      error = at + " is out of bounds";
      return false;
    }
    if (k > 0 && !name_before(reference_name(k - 1), reference_name(k))) {
      error = "reference names are not in order";
      return false;
    }
    const std::uint64_t first = reference_field(k, 2);
    const std::uint64_t end = k + 1 < _reference_count ? reference_field(k + 1, 2) : _runs.size();
    const std::uint64_t count = reference_field(k, 3);
    if (count == 0 || first > _runs.size() || end < first || end > _runs.size() || end - first < 2 * count) {
      error = at + " has its run out of bounds";
      return false;
    }
  }
  return true;
}

bool SegmentReader::check_vias(std::string& error) {
  if (_vias.size() % kViaEntry != 0) {
    error = "via table is not whole entries";
    return false;
  }
  _via_count = _vias.size() / kViaEntry;
  for (std::size_t k = 0; k < _via_count; ++k) {
    const auto offset = get<std::uint32_t>(_vias, k * kViaEntry);
    const auto length = get<std::uint32_t>(_vias, k * kViaEntry + 4);
    if (length == 0 || offset > _strings.size() || length > _strings.size() - offset) {
      error = "via " + std::to_string(k) + " is out of bounds";
      return false;
    }
    if (k > 0 && !(via(k - 1) < via(k))) {
      error = "vias are not in order";
      return false;
    }
  }
  return true;
}

std::string_view SegmentReader::via(std::size_t index) const {
  return _strings.substr(get<std::uint32_t>(_vias, index * kViaEntry), get<std::uint32_t>(_vias, index * kViaEntry + 4));
}

std::uint32_t SegmentReader::reference_field(std::size_t index, std::size_t field) const {
  return get<std::uint32_t>(_references, index * kReferenceEntry + field * 4);
}

std::string_view SegmentReader::reference_name(std::size_t index) const { return _strings.substr(reference_field(index, 0), reference_field(index, 1)); }

std::vector<Reference> SegmentReader::reference_run(std::size_t index) const {
  std::vector<Reference> out;
  std::size_t at = reference_field(index, 2);
  const std::size_t end = index + 1 < _reference_count ? reference_field(index + 1, 2) : _runs.size();
  const std::size_t count = reference_field(index, 3);
  out.reserve(count);
  std::uint64_t file = 0;
  std::uint64_t line = 0;
  for (std::size_t n = 0; n < count; ++n) {
    const auto file_delta = get_varint(_runs, at, end);
    if (!file_delta || *file_delta >= _file_count - file) break;
    if (*file_delta != 0) line = 0;
    file += *file_delta;
    const auto shifted = get_varint(_runs, at, end);
    if (!shifted || (*shifted >> 4) > 0xffffffffu - line) break;
    line += *shifted >> 4;
    const std::uint64_t written = (*shifted >> 1) & 7u;
    if (line == 0 || written > static_cast<std::uint64_t>(core::OccurrenceForm::unknown)) break;
    const auto form = static_cast<core::OccurrenceForm>(written);
    std::string_view through;
    if (has_via(form)) {
      const auto reached = get_varint(_runs, at, end);
      if (!reached || *reached >= _via_count) break;
      through = via(*reached);
    }
    out.push_back(Reference{static_cast<std::uint32_t>(file), static_cast<std::uint32_t>(line),
                            (*shifted & 1u) != 0 ? core::OccurrenceRole::call : core::OccurrenceRole::reference, form, through});
  }
  return out;
}

std::vector<Reference> SegmentReader::references(std::string_view name) const {
  std::size_t lo = 0;
  std::size_t hi = _reference_count;
  while (lo < hi) {
    const std::size_t mid = lo + (hi - lo) / 2;
    if (name_before(reference_name(mid), name)) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  if (lo == _reference_count || reference_name(lo) != name) return {};
  return reference_run(lo);
}

std::uint32_t SegmentReader::entry(std::size_t index, std::size_t field) const { return get<std::uint32_t>(_trigrams, index * kTrigramEntry + field * 4); }

std::vector<std::uint32_t> SegmentReader::run(std::size_t index) const {
  std::vector<std::uint32_t> out;
  const std::size_t first = entry(index, 1);
  const std::size_t n = entry(index, 2);
  out.reserve(n);
  for (std::size_t k = 0; k < n; ++k) {
    const std::uint32_t f = get<std::uint32_t>(_postings, (first + k) * 4);
    if (f >= _file_count || (!out.empty() && f <= out.back())) break;
    out.push_back(f);
  }
  return out;
}

std::vector<std::uint32_t> SegmentReader::postings(std::uint32_t trigram) const {
  std::size_t lo = 0;
  std::size_t hi = _trigram_count;
  while (lo < hi) {
    const std::size_t mid = lo + (hi - lo) / 2;
    if (entry(mid, 0) < trigram) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  if (lo == _trigram_count || entry(lo, 0) != trigram) return {};
  return run(lo);
}

FileRecord SegmentReader::file(std::size_t index) const {
  const std::size_t at = index * kFileRecord;
  FileRecord record;
  record.path = _strings.substr(get<std::uint32_t>(_files, at), get<std::uint32_t>(_files, at + 4));
  record.size = get<std::uint64_t>(_files, at + 8);
  record.mtime_ns = get<std::int64_t>(_files, at + 16);
  record.inode = get<std::uint64_t>(_files, at + 24);
  record.hash = get<std::uint64_t>(_files, at + 32);
  record.kind = static_cast<core::FileKind>(get<std::uint8_t>(_files, at + 40));
  record.language = static_cast<core::Language>(get<std::uint8_t>(_files, at + 41));
  return record;
}

bool SegmentReader::check_relations(std::string& error) {
  if (_relations.size() % kRelationRecord != 0) {
    error = "relation table is not whole records";
    return false;
  }
  _relation_count = _relations.size() / kRelationRecord;
  std::uint32_t previous = 0;
  for (std::size_t i = 0; i < _relation_count; ++i) {
    const std::string at = "relation " + std::to_string(i);
    const std::uint32_t file = relation_field(i, 0);
    if (file >= _file_count || file < previous) {
      error = at + " names no file, or is out of file order";
      return false;
    }
    previous = file;
    const std::uint32_t offset = relation_field(i, 8);
    const std::uint32_t length = relation_field(i, 12);
    if (length == 0 || offset > _strings.size() || length > _strings.size() - offset) {
      error = at + " has its target out of bounds";
      return false;
    }
    if (relation_field(i, 16) == 0) {
      error = at + " has no line";
      return false;
    }
    if (get<std::uint8_t>(_relations, i * kRelationRecord + 20) > static_cast<std::uint8_t>(core::RelationKind::implements)) {
      error = at + " has an unknown kind";
      return false;
    }
    const std::uint32_t from = relation_field(i, 4);
    if (from != kNone) {
      const auto [first, last] = symbols_of(file);
      if (from < first || from >= last) {
        error = at + " names a symbol of another file";
        return false;
      }
    }
  }
  return true;
}

std::uint32_t SegmentReader::relation_field(std::size_t index, std::size_t offset) const {
  return get<std::uint32_t>(_relations, index * kRelationRecord + offset);
}

RelationRecord SegmentReader::relation(std::size_t index) const {
  RelationRecord r;
  r.file = relation_field(index, 0);
  const std::uint32_t from = relation_field(index, 4);
  r.from = from == kNone ? -1 : std::int64_t{from};
  r.target = _strings.substr(relation_field(index, 8), relation_field(index, 12));
  r.line = relation_field(index, 16);
  r.kind = static_cast<core::RelationKind>(get<std::uint8_t>(_relations, index * kRelationRecord + 20));
  return r;
}

std::vector<core::Relation> SegmentReader::file_relations(std::size_t file) const {
  std::vector<core::Relation> out;
  std::size_t lo = 0;
  std::size_t hi = _relation_count;
  while (lo < hi) {
    const std::size_t mid = lo + (hi - lo) / 2;
    if (relation_field(mid, 0) < file) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  const std::size_t first_symbol = symbols_of(file).first;
  for (std::size_t i = lo; i < _relation_count && relation_field(i, 0) == file; ++i) {
    const RelationRecord r = relation(i);
    out.push_back(
        core::Relation{r.kind, std::string(r.target), r.from < 0 ? -1 : static_cast<std::int32_t>(r.from - static_cast<std::int64_t>(first_symbol)), r.line});
  }
  return out;
}

bool SegmentReader::check_terms(std::string& error) {
  if (_terms.size() % kTermEntry != 0) {
    error = "term table is not whole entries";
    return false;
  }
  _term_count = _terms.size() / kTermEntry;
  for (std::size_t k = 0; k < _term_count; ++k) {
    const std::string at = "term " + std::to_string(k);
    const std::uint32_t offset = term_field(k, 0);
    const std::uint32_t length = term_field(k, 1);
    if (length == 0 || offset > _strings.size() || length > _strings.size() - offset) {
      error = at + " is out of bounds";
      return false;
    }
    if (k > 0 && !(term_text(k - 1) < term_text(k))) {
      error = "terms are not in order";
      return false;
    }
    const std::uint64_t first = term_field(k, 2);
    const std::uint64_t end = k + 1 < _term_count ? term_field(k + 1, 2) : _term_runs.size();
    const std::uint64_t count = term_field(k, 3);
    if (count == 0 || first > _term_runs.size() || end < first || end > _term_runs.size() || end - first < 2 * count) {
      error = at + " has its run out of bounds";
      return false;
    }
  }
  if (_lengths.size() != 4 * document_count()) {
    error = "document lengths are not one for each document";
    return false;
  }
  return true;
}

std::uint32_t SegmentReader::term_field(std::size_t index, std::size_t field) const { return get<std::uint32_t>(_terms, index * kTermEntry + field * 4); }

std::string_view SegmentReader::term_text(std::size_t index) const { return _strings.substr(term_field(index, 0), term_field(index, 1)); }

std::vector<TermPosting> SegmentReader::term_run(std::size_t index) const {
  std::vector<TermPosting> out;
  std::size_t at = term_field(index, 2);
  const std::size_t end = index + 1 < _term_count ? term_field(index + 1, 2) : _term_runs.size();
  const std::size_t count = term_field(index, 3);
  const std::uint64_t documents = document_count();
  out.reserve(count);
  std::uint64_t document = 0;
  for (std::size_t n = 0; n < count; ++n) {
    const auto delta = get_varint(_term_runs, at, end);
    if (!delta || (n > 0 && *delta == 0) || *delta >= documents - document) break;
    document += *delta;
    const auto weight = get_varint(_term_runs, at, end);
    if (!weight || *weight == 0 || *weight > 0xffffffffu) break;
    out.push_back(TermPosting{static_cast<std::uint32_t>(document), static_cast<std::uint32_t>(*weight)});
  }
  return out;
}

std::uint32_t SegmentReader::document_length(std::size_t document) const {
  return document < document_count() ? get<std::uint32_t>(_lengths, document * 4) : 0;
}

std::vector<TermPosting> SegmentReader::term_postings(std::string_view term) const {
  std::size_t lo = 0;
  std::size_t hi = _term_count;
  while (lo < hi) {
    const std::size_t mid = lo + (hi - lo) / 2;
    if (term_text(mid) < term) {
      lo = mid + 1;
    } else {
      hi = mid;
    }
  }
  if (lo == _term_count || term_text(lo) != term) return {};
  return term_run(lo);
}

std::vector<std::vector<core::TermCount>> SegmentReader::terms_by_file() const {
  std::vector<std::vector<core::TermCount>> out(_file_count);
  std::vector<std::size_t> first(_file_count);
  for (std::size_t f = 0; f < _file_count; ++f) first[f] = symbols_of(f).first;
  for_each_term([&](std::string_view term, const TermPosting& p) {
    if (p.document < _symbol_count) {
      const std::uint32_t file = symbol_field(p.document, 0);
      out[file].push_back(core::TermCount{std::string(term), static_cast<std::int32_t>(p.document - first[file]), p.count});
    } else {
      out[p.document - _symbol_count].push_back(core::TermCount{std::string(term), -1, p.count});
    }
  });
  return out;
}

}  // namespace argus::store
