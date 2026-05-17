#pragma once

#include "proto_automations/value.hpp"

#include <functional>
#include <vector>

namespace proto_automations {

/**
 * Root state as a MESSAGE Value. Path is a chain of field tags from root.
 * Emits optional notifications when a leaf value at `path` is replaced (including root replace).
 */
class StateTree {
public:
    using ChangeFn =
        std::function<void(const std::vector<std::uint32_t>& path, const Value* old_v, const Value& new_v)>;

    StateTree();

    void set_change_sink(ChangeFn fn);

    /** Replace entire root message content (root stays kMessage). */
    void replace_root_message(Value message_value);

    /** Merge top-level fields from message_value into root; preserves existing fields not in message_value. */
    void merge_message(Value message_value);

    void reset_empty_root();

    const Value& root() const { return root_; }
    Value& root_mut() { return root_; }

    const Value* get_at_path(const std::vector<std::uint32_t>& path) const;

    /** Set leaf at path; creates intermediate MESSAGE nodes as needed. */
    bool set_at_path(const std::vector<std::uint32_t>& path, Value leaf);

private:
    Value root_;
    ChangeFn sink_;

    static Value* navigate_mut(Value* cur, const std::vector<std::uint32_t>& path, std::size_t depth);
    static const Value* navigate_const(const Value* cur, const std::vector<std::uint32_t>& path,
                                         std::size_t depth);
    void notify_path(const std::vector<std::uint32_t>& path, const Value* old_ptr, const Value& new_v);
};

} // namespace proto_automations
