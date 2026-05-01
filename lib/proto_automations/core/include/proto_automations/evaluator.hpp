#pragma once

#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/value.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace proto_automations {

namespace detail {
struct ExprEvaluatorState;
}

class StateTree;

class ExprEvaluator {
public:
    ExprEvaluator();
    ~ExprEvaluator();
    ExprEvaluator(ExprEvaluator&&) noexcept;
    ExprEvaluator& operator=(ExprEvaluator&&) noexcept;
    ExprEvaluator(const ExprEvaluator&) = delete;
    ExprEvaluator& operator=(const ExprEvaluator&) = delete;

    void reset(std::size_t expr_node_count);

    bool eval_bool(const LoadedSpec& spec, std::uint32_t root_idx, const StateTree& state,
                   std::uint64_t now_ms, std::string& err);

    bool eval_as_value(const LoadedSpec& spec, std::uint32_t root_idx, const StateTree& state,
                       std::uint64_t now_ms, Value& out, std::string& err);

private:
    std::unique_ptr<detail::ExprEvaluatorState> st_;
};

} // namespace proto_automations
