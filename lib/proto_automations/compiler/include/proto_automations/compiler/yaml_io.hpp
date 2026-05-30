#pragma once
#include "spec_source.hpp"
#include "error.hpp"
#include <string>

namespace proto_automations::compiler {

// Parse YAML text into a SpecSource in-memory model.
// Throws CompileError with line/column info on parse or schema errors.
SpecSource parse_yaml(const std::string& yaml_text);

// Serialize a SpecSource back to canonical YAML text.
// The output is stable: parse_yaml(emit_yaml(s)) produces a semantically
// equivalent SpecSource (same fields, same ordering).
std::string emit_yaml(const SpecSource& spec);

} // namespace proto_automations::compiler
