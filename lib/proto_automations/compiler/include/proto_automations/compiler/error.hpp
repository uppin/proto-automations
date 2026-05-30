#pragma once
#include <stdexcept>
#include <string>

namespace proto_automations::compiler {

struct CompileError : std::runtime_error {
    int line   = 0; // 1-based; 0 = unknown
    int column = 0; // 1-based; 0 = unknown

    explicit CompileError(const std::string& msg, int line = 0, int column = 0)
        : std::runtime_error(msg), line(line), column(column) {}
};

} // namespace proto_automations::compiler
