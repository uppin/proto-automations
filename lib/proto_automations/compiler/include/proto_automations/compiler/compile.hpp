#pragma once
#include "spec_source.hpp"
#include "descriptor_bundle.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace proto_automations::compiler {

struct CompileResult {
    std::vector<uint8_t> bytes; // AutomationSpec wire bytes; empty on error
    std::string          error; // non-empty on failure
};

// Compile a SpecSource + DescriptorBundle into AutomationSpec wire bytes.
// Throws CompileError on semantic errors (unknown names, validation failures, etc.).
CompileResult compile(const SpecSource& spec, const DescriptorBundle& bundle);

} // namespace proto_automations::compiler
