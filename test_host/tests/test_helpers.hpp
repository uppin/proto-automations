#pragma once

#include "proto_automations/action_runtime.hpp"
#include "proto_automations/engine.hpp"
#include "proto_automations/loaded_spec.hpp"
#include "proto_automations/ports.hpp"

#include <pb_decode.h>
#include <pb_encode.h>

#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace proto_automations::test {

template <typename T>
T* pb_alloc(pb_size_t& count_field, pb_size_t n) {
    auto* p = static_cast<T*>(calloc(n, sizeof(T)));
    count_field = n;
    return p;
}

struct SpecGuard {
    proto_automations_AutomationSpec spec = proto_automations_AutomationSpec_init_zero;
    ~SpecGuard() { pb_release(proto_automations_AutomationSpec_fields, &spec); }
    SpecGuard() = default;
    SpecGuard(const SpecGuard&) = delete;
    SpecGuard& operator=(const SpecGuard&) = delete;
};

inline void append_varint(std::vector<std::uint8_t>& o, std::uint64_t v) {
    while (v >= 0x80) {
        o.push_back(static_cast<std::uint8_t>((v & 0x7F) | 0x80));
        v >>= 7;
    }
    o.push_back(static_cast<std::uint8_t>(v));
}

inline void append_tag(std::vector<std::uint8_t>& o, std::uint32_t field_num, int wire_type) {
    append_varint(o, (static_cast<std::uint64_t>(field_num) << 3) | static_cast<unsigned>(wire_type & 7));
}

inline bool encode_spec(const proto_automations_AutomationSpec& spec, std::vector<std::uint8_t>& out) {
    std::vector<std::uint8_t> buf(65536);
    pb_ostream_t stream = pb_ostream_from_buffer(buf.data(), buf.size());
    if (!pb_encode(&stream, proto_automations_AutomationSpec_fields, &spec))
        return false;
    out.assign(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(stream.bytes_written));
    return true;
}

struct FakeClock final : IClock {
    mutable std::uint64_t t = 0;
    std::uint64_t now_ms() const override { return t; }
};

struct FakeHandlers final : IHandlerRegistry {
    std::map<std::string, int> calls;
    bool call(const char* name, const Value* args, std::size_t arg_count) override {
        (void)args;
        (void)arg_count;
        calls[name]++;
        return true;
    }
};

struct FakeEmit final : IEmitSink {
    struct Rec {
        std::uint32_t id = 0;
        std::vector<std::uint8_t> data;
    };
    std::vector<Rec> records;
    void emit(std::uint32_t message_id, const std::uint8_t* data, std::size_t len) override {
        records.push_back({message_id, std::vector<std::uint8_t>(data, data + len)});
    }
};

/**
 * Scriptable IActionRuntime keyed by action_id: per-action status (default kSuccess),
 * start/tick/halt call counts, an ordered halt log for preemption assertions, optional
 * results emitted on success, and the last evaluated args captured per action.
 */
struct FakeActionRuntime final : IActionRuntime {
    std::map<std::uint32_t, NodeStatus> status;
    std::map<std::uint32_t, int> start_calls;
    std::map<std::uint32_t, int> tick_calls;
    std::map<std::uint32_t, int> halt_calls;
    std::vector<std::uint32_t> halt_order;
    std::map<std::uint32_t, Value> results;
    std::map<std::uint32_t, std::vector<Value>> last_args;
    std::map<std::uint32_t, std::set<std::uint32_t>> handles; // action_id -> distinct handles

    /** Total times an action was driven this run (first start + subsequent ticks). */
    int invocations(std::uint32_t action_id) const {
        int n = 0;
        auto a = start_calls.find(action_id);
        if (a != start_calls.end())
            n += a->second;
        auto b = tick_calls.find(action_id);
        if (b != tick_calls.end())
            n += b->second;
        return n;
    }

    NodeStatus drive(std::uint32_t action_id, const Value* args, std::size_t arg_count,
                     Value& out_result) {
        last_args[action_id] = std::vector<Value>(args, args + arg_count);
        auto it = status.find(action_id);
        NodeStatus s = it == status.end() ? NodeStatus::kSuccess : it->second;
        if (s == NodeStatus::kSuccess) {
            auto r = results.find(action_id);
            if (r != results.end())
                out_result = r->second;
        }
        return s;
    }

    NodeStatus start_action(std::uint32_t handle, std::uint32_t action_id, const Value* args,
                            std::size_t arg_count, Value& out_result) override {
        handles[action_id].insert(handle);
        start_calls[action_id]++;
        return drive(action_id, args, arg_count, out_result);
    }
    NodeStatus tick_action(std::uint32_t handle, std::uint32_t action_id, const Value* args,
                           std::size_t arg_count, Value& out_result) override {
        handles[action_id].insert(handle);
        tick_calls[action_id]++;
        return drive(action_id, args, arg_count, out_result);
    }
    void halt_action(std::uint32_t handle, std::uint32_t action_id) override {
        (void)handle;
        halt_calls[action_id]++;
        halt_order.push_back(action_id);
    }
};

} // namespace proto_automations::test
