//
// Argus - The Code Map
//
// Copyright (C) 2026 Tom Cully <mail@tomcully.com>
// Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
//

#pragma once

// Types as text: what a declaration says of the type a member access reaches. Pure functions over
// what was written, with no syntax tree, so that the walks and the queries read a local's type and
// a field's signature by one rule. They decide nothing a compiler would: no aliases, no overloads.

#include <string>
#include <string_view>

#include "argus/core/model.h"

namespace argus::lang {

// The type `x.name` (or `x->name`, with `arrow`) reaches when x is declared with the type
// `declared`, as a qualified name without template arguments. Through `.` it is the type itself;
// through `->` what a pointer points to, or the first template argument (a smart pointer, an
// optional). Empty when the text does not say: `auto`, `decltype`, an overloaded `->`.
std::string reached_type(core::Language language, std::string_view declared, bool arrow);

// The declared type in a field's or a variable's signature (`port::Files& _files`), as written:
// the text before `name`, where `name` is the declarator. Empty when the signature does not
// declare `name` so.
std::string declared_type(core::Language language, std::string_view signature, std::string_view name);

// The declared type of an element of a value declared `declared`, as written: the first template
// argument of a container, or what a pointer points to. Empty when the text does not say, and for
// a map, whose elements are not its first argument.
std::string element_type(core::Language language, std::string_view declared);

}  // namespace argus::lang
