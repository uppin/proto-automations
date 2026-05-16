#include "proto_automations/evaluator.hpp"

#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/state_tree.hpp"

#include <cmath>
#include <deque>
#include <limits>
#include <vector>

namespace proto_automations {
namespace eval_impl {

enum class EvalKind { kInvalid, kBool, kNumber, kString, kBytes };

struct EvalValue {
    EvalKind kind = EvalKind::kInvalid;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<std::uint8_t> bytes;

    static EvalValue invalid() { return {}; }
    static EvalValue boolean(bool x) {
        EvalValue v;
        v.kind = EvalKind::kBool;
        v.b = x;
        return v;
    }
    static EvalValue number(double x) {
        EvalValue v;
        v.kind = EvalKind::kNumber;
        v.n = x;
        return v;
    }
    static EvalValue str(std::string x) {
        EvalValue v;
        v.kind = EvalKind::kString;
        v.s = std::move(x);
        return v;
    }
    static EvalValue bin(std::vector<std::uint8_t> x) {
        EvalValue v;
        v.kind = EvalKind::kBytes;
        v.bytes = std::move(x);
        return v;
    }

    bool as_bool() const {
        switch (kind) {
        case EvalKind::kBool:
            return b;
        case EvalKind::kNumber:
            return n != 0.0 && !std::isnan(n);
        case EvalKind::kString:
            return !s.empty();
        case EvalKind::kBytes:
            return !bytes.empty();
        default:
            return false;
        }
    }

    double as_number() const {
        switch (kind) {
        case EvalKind::kBool:
            return b ? 1.0 : 0.0;
        case EvalKind::kNumber:
            return n;
        case EvalKind::kString:
            return static_cast<double>(s.size());
        case EvalKind::kBytes:
            return static_cast<double>(bytes.size());
        default:
            return std::numeric_limits<double>::quiet_NaN();
        }
    }

    bool operator==(const EvalValue& o) const {
        if (kind != o.kind)
            return false;
        switch (kind) {
        case EvalKind::kBool:
            return b == o.b;
        case EvalKind::kNumber:
            return n == o.n || (std::isnan(n) && std::isnan(o.n));
        case EvalKind::kString:
            return s == o.s;
        case EvalKind::kBytes:
            return bytes == o.bytes;
        default:
            return true;
        }
    }
};

EvalValue from_runtime_value(const Value* pv) {
    if (!pv)
        return EvalValue::boolean(false);
    const Value& v = *pv;
    switch (v.kind) {
    case ValueKind::kBool:
        return EvalValue::boolean(v.b);
    case ValueKind::kInt64:
        return EvalValue::number(static_cast<double>(v.i64));
    case ValueKind::kUint64:
        return EvalValue::number(static_cast<double>(v.u64));
    case ValueKind::kDouble:
        return EvalValue::number(v.d);
    case ValueKind::kString:
        return EvalValue::str(v.str);
    case ValueKind::kBytes:
        return EvalValue::bin(v.bytes);
    case ValueKind::kMessage:
        return EvalValue::boolean(!v.fields.empty());
    case ValueKind::kRepeated:
        return EvalValue::number(static_cast<double>(v.items.size()));
    }
    return EvalValue::invalid();
}

EvalValue from_scalar(const proto_automations_ScalarConst& c) {
    Value tmp = value_from_scalar_pb(c);
    return from_runtime_value(&tmp);
}

struct EdgeSlot {
    bool has_prev_bool = false;
    bool prev_bool = false;
    bool has_prev_val = false;
    EvalValue prev_val;
};

struct DurationSlot {
    bool tracking = false;
    std::uint64_t true_since = 0;
};

struct WindowSlot {
    std::deque<std::pair<std::uint64_t, double>> samples;
};

struct ExprEvaluatorState {
    std::vector<EdgeSlot> edge;
    std::vector<DurationSlot> duration;
    std::vector<WindowSlot> window;

    void resize(std::size_t n) {
        edge.assign(n, {});
        duration.assign(n, {});
        window.assign(n, {});
    }
};

EvalValue eval_node(std::uint32_t idx, const LoadedSpec& spec, const StateTree& state,
                    std::uint64_t now_ms, ExprEvaluatorState& gs, std::string& err);

EvalValue eval_children_cmp(const proto_automations_ExprNode& n, const LoadedSpec& spec,
                            const StateTree& state, std::uint64_t now_ms, ExprEvaluatorState& gs,
                            std::string& err, proto_automations_CmpOp op) {
    if (n.child_indices_count != 2)
        return EvalValue::invalid();
    EvalValue L = eval_node(n.child_indices[0], spec, state, now_ms, gs, err);
    EvalValue R = eval_node(n.child_indices[1], spec, state, now_ms, gs, err);
    if (!err.empty())
        return EvalValue::invalid();

    if (L.kind == EvalKind::kString && R.kind == EvalKind::kString) {
        int c = L.s.compare(R.s);
        switch (op) {
        case proto_automations_CmpOp_CMP_OP_EQ:
            return EvalValue::boolean(c == 0);
        case proto_automations_CmpOp_CMP_OP_NE:
            return EvalValue::boolean(c != 0);
        default:
            err = "invalid cmp for strings";
            return EvalValue::invalid();
        }
    }

    double a = L.as_number();
    double b = R.as_number();
    switch (op) {
    case proto_automations_CmpOp_CMP_OP_EQ:
        return EvalValue::boolean(a == b || (std::isnan(a) && std::isnan(b)));
    case proto_automations_CmpOp_CMP_OP_NE:
        return EvalValue::boolean(!(a == b || (std::isnan(a) && std::isnan(b))));
    case proto_automations_CmpOp_CMP_OP_LT:
        return EvalValue::boolean(a < b);
    case proto_automations_CmpOp_CMP_OP_LE:
        return EvalValue::boolean(a <= b);
    case proto_automations_CmpOp_CMP_OP_GT:
        return EvalValue::boolean(a > b);
    case proto_automations_CmpOp_CMP_OP_GE:
        return EvalValue::boolean(a >= b);
    default:
        err = "bad cmp op";
        return EvalValue::invalid();
    }
}

EvalValue eval_children_arith(const proto_automations_ExprNode& n, const LoadedSpec& spec,
                              const StateTree& state, std::uint64_t now_ms, ExprEvaluatorState& gs,
                              std::string& err) {
    if (n.child_indices_count != 2)
        return EvalValue::invalid();
    EvalValue L = eval_node(n.child_indices[0], spec, state, now_ms, gs, err);
    EvalValue R = eval_node(n.child_indices[1], spec, state, now_ms, gs, err);
    double a = L.as_number();
    double b = R.as_number();
    switch (n.arith_op) {
    case proto_automations_ArithOp_ARITH_OP_ADD:
        return EvalValue::number(a + b);
    case proto_automations_ArithOp_ARITH_OP_SUB:
        return EvalValue::number(a - b);
    case proto_automations_ArithOp_ARITH_OP_MUL:
        return EvalValue::number(a * b);
    case proto_automations_ArithOp_ARITH_OP_DIV:
        if (b == 0.0) {
            err = "div0";
            return EvalValue::invalid();
        }
        return EvalValue::number(a / b);
    case proto_automations_ArithOp_ARITH_OP_MOD:
        if (b == 0.0) {
            err = "mod0";
            return EvalValue::invalid();
        }
        return EvalValue::number(std::fmod(a, b));
    default:
        err = "bad arith";
        return EvalValue::invalid();
    }
}

EvalValue eval_node(std::uint32_t idx, const LoadedSpec& spec, const StateTree& state,
                    std::uint64_t now_ms, ExprEvaluatorState& gs, std::string& err) {
    err.clear();
    if (idx >= static_cast<std::uint32_t>(spec.spec.expr_nodes_count)) {
        err = "expr index OOB";
        return EvalValue::invalid();
    }
    const proto_automations_ExprNode& n = spec.spec.expr_nodes[idx];

    switch (n.kind) {
    case proto_automations_ExprKind_EXPR_KIND_FIELD_REF: {
        std::vector<std::uint32_t> path(n.field_path, n.field_path + n.field_path_count);
        const Value* pv = state.get_at_path(path);
        return from_runtime_value(pv);
    }
    case proto_automations_ExprKind_EXPR_KIND_CONST:
        return from_scalar(n.const_value);
    case proto_automations_ExprKind_EXPR_KIND_NAMED_REF: {
        if (!n.named_ref) {
            err = "named ref null";
            return EvalValue::invalid();
        }
        auto it = spec.named_roots.find(n.named_ref);
        if (it == spec.named_roots.end()) {
            err = "named ref missing";
            return EvalValue::invalid();
        }
        return eval_node(it->second, spec, state, now_ms, gs, err);
    }
    case proto_automations_ExprKind_EXPR_KIND_CMP:
        return eval_children_cmp(n, spec, state, now_ms, gs, err, n.cmp_op);
    case proto_automations_ExprKind_EXPR_KIND_ARITH:
        return eval_children_arith(n, spec, state, now_ms, gs, err);
    case proto_automations_ExprKind_EXPR_KIND_LOGIC: {
        if (n.logic_op == proto_automations_LogicOp_LOGIC_OP_NOT) {
            if (n.child_indices_count != 1)
                return EvalValue::invalid();
            EvalValue inner = eval_node(n.child_indices[0], spec, state, now_ms, gs, err);
            return EvalValue::boolean(!inner.as_bool());
        }
        if (n.child_indices_count < 2)
            return EvalValue::invalid();
        if (n.logic_op == proto_automations_LogicOp_LOGIC_OP_AND) {
            for (pb_size_t i = 0; i < n.child_indices_count; ++i) {
                EvalValue v = eval_node(n.child_indices[i], spec, state, now_ms, gs, err);
                if (!v.as_bool())
                    return EvalValue::boolean(false);
            }
            return EvalValue::boolean(true);
        }
        for (pb_size_t i = 0; i < n.child_indices_count; ++i) {
            EvalValue v = eval_node(n.child_indices[i], spec, state, now_ms, gs, err);
            if (v.as_bool())
                return EvalValue::boolean(true);
        }
        return EvalValue::boolean(false);
    }
    case proto_automations_ExprKind_EXPR_KIND_EDGE: {
        if (idx >= gs.edge.size())
            gs.edge.resize(spec.spec.expr_nodes_count);
        EvalValue inner = eval_node(n.child_indices[0], spec, state, now_ms, gs, err);
        bool cur_b = inner.as_bool();
        EvalValue cur_v = inner;

        EdgeSlot& sl = gs.edge[idx];
        EvalValue out = EvalValue::boolean(false);

        switch (n.edge_kind) {
        case proto_automations_EdgeKind_EDGE_KIND_RISING:
            if (sl.has_prev_bool)
                out = EvalValue::boolean(!sl.prev_bool && cur_b);
            sl.has_prev_bool = true;
            sl.prev_bool = cur_b;
            break;
        case proto_automations_EdgeKind_EDGE_KIND_FALLING:
            if (sl.has_prev_bool)
                out = EvalValue::boolean(sl.prev_bool && !cur_b);
            sl.has_prev_bool = true;
            sl.prev_bool = cur_b;
            break;
        case proto_automations_EdgeKind_EDGE_KIND_CHANGED:
            if (sl.has_prev_val)
                out = EvalValue::boolean(!(cur_v == sl.prev_val));
            sl.has_prev_val = true;
            sl.prev_val = cur_v;
            break;
        default:
            err = "bad edge kind";
            return EvalValue::invalid();
        }
        return out;
    }
    case proto_automations_ExprKind_EXPR_KIND_FOR_DURATION: {
        if (idx >= gs.duration.size())
            gs.duration.resize(spec.spec.expr_nodes_count);
        EvalValue inner = eval_node(n.child_indices[0], spec, state, now_ms, gs, err);
        bool cur = inner.as_bool();
        DurationSlot& ds = gs.duration[idx];
        if (!cur) {
            ds.tracking = false;
            return EvalValue::boolean(false);
        }
        if (!ds.tracking) {
            ds.tracking = true;
            ds.true_since = now_ms;
        }
        return EvalValue::boolean(now_ms - ds.true_since >= n.duration_ms);
    }
    case proto_automations_ExprKind_EXPR_KIND_WINDOW: {
        if (idx >= gs.window.size())
            gs.window.resize(spec.spec.expr_nodes_count);
        EvalValue inner = eval_node(n.child_indices[0], spec, state, now_ms, gs, err);
        double sample = inner.as_number();
        if (std::isnan(sample))
            sample = 0.0;
        WindowSlot& ws = gs.window[idx];
        ws.samples.push_back({now_ms, sample});
        const std::uint64_t win = n.window_ms;
        while (!ws.samples.empty() && ws.samples.front().first + win < now_ms)
            ws.samples.pop_front();

        if (ws.samples.empty())
            return EvalValue::number(0.0);

        switch (n.aggr_kind) {
        case proto_automations_AggrKind_AGGR_KIND_COUNT:
            return EvalValue::number(static_cast<double>(ws.samples.size()));
        case proto_automations_AggrKind_AGGR_KIND_SUM: {
            double s = 0;
            for (auto& p : ws.samples)
                s += p.second;
            return EvalValue::number(s);
        }
        case proto_automations_AggrKind_AGGR_KIND_MIN: {
            double m = ws.samples.front().second;
            for (auto& p : ws.samples)
                m = std::min(m, p.second);
            return EvalValue::number(m);
        }
        case proto_automations_AggrKind_AGGR_KIND_MAX: {
            double m = ws.samples.front().second;
            for (auto& p : ws.samples)
                m = std::max(m, p.second);
            return EvalValue::number(m);
        }
        case proto_automations_AggrKind_AGGR_KIND_AVG: {
            double s = 0;
            for (auto& p : ws.samples)
                s += p.second;
            return EvalValue::number(s / static_cast<double>(ws.samples.size()));
        }
        default:
            err = "bad aggr";
            return EvalValue::invalid();
        }
    }
    default:
        err = "unknown expr kind";
        return EvalValue::invalid();
    }
}

Value to_storage_value(const EvalValue& ev) {
    switch (ev.kind) {
    case EvalKind::kBool:
        return Value::Bool(ev.b);
    case EvalKind::kNumber:
        return Value::Double(ev.n);
    case EvalKind::kString:
        return Value::String(ev.s);
    case EvalKind::kBytes:
        return Value::Bytes(ev.bytes);
    default:
        return Value::Bool(false);
    }
}

} // namespace eval_impl

// detail::ExprEvaluatorState matches eval_impl::ExprEvaluatorState layout
namespace detail {
struct ExprEvaluatorState : eval_impl::ExprEvaluatorState {};
}

ExprEvaluator::ExprEvaluator() : st_(std::make_unique<detail::ExprEvaluatorState>()) {}

ExprEvaluator::~ExprEvaluator() = default;

ExprEvaluator::ExprEvaluator(ExprEvaluator&&) noexcept = default;

ExprEvaluator& ExprEvaluator::operator=(ExprEvaluator&&) noexcept = default;

void ExprEvaluator::reset(std::size_t expr_node_count) {
    static_cast<eval_impl::ExprEvaluatorState*>(st_.get())->resize(expr_node_count);
}

bool ExprEvaluator::eval_bool(const LoadedSpec& spec, std::uint32_t root_idx,
                              const StateTree& state, std::uint64_t now_ms, std::string& err) {
    auto* gs = static_cast<eval_impl::ExprEvaluatorState*>(st_.get());
    eval_impl::EvalValue v =
        eval_impl::eval_node(root_idx, spec, state, now_ms, *gs, err);
    return v.as_bool();
}

bool ExprEvaluator::eval_as_value(const LoadedSpec& spec, std::uint32_t root_idx,
                                  const StateTree& state, std::uint64_t now_ms, Value& out,
                                  std::string& err) {
    auto* gs = static_cast<eval_impl::ExprEvaluatorState*>(st_.get());
    eval_impl::EvalValue v =
        eval_impl::eval_node(root_idx, spec, state, now_ms, *gs, err);
    if (!err.empty())
        return false;
    out = eval_impl::to_storage_value(v);
    return true;
}

} // namespace proto_automations
