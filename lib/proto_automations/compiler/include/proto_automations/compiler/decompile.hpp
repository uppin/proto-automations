#pragma once
#include "spec_source.hpp"
#include "descriptor_bundle.hpp"
#include <cstdint>
#include <string>

namespace proto_automations::compiler {

struct DecompileResult {
    std::string yaml;  // human-readable YAML; empty on error
    std::string error; // non-empty on failure
};

// Decompile AutomationSpec wire bytes back into a SpecSource.
// Throws CompileError on structural errors (dangling child_index, unknown ExprKind, etc.).
DecompileResult decompile(const uint8_t* spec_bytes, size_t spec_len,
                          const DescriptorBundle& bundle);

} // namespace proto_automations::compiler
