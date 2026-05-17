#include "proto_automations/state_tree.hpp"

namespace proto_automations {

StateTree::StateTree() {
    root_.kind = ValueKind::kMessage;
    root_.fields.clear();
}

StateTree::WatchId StateTree::watch(const std::vector<std::uint32_t>& path, WatchFn fn) {
    WatchId id = next_id_++;
    watches_[id] = {path, std::move(fn)};
    return id;
}

bool StateTree::unwatch(WatchId id) {
    return watches_.erase(id) > 0;
}

void StateTree::reset_empty_root() {
    Value old = std::move(root_);
    root_.kind = ValueKind::kMessage;
    root_.fields.clear();
    notify_path({}, &old, root_);
}

void StateTree::replace_root_message(Value message_value) {
    if (message_value.kind != ValueKind::kMessage)
        message_value = Value::Message({});

    Value old = std::move(root_);
    root_ = std::move(message_value);
    notify_path({}, &old, root_);
}

void StateTree::merge_message(Value message_value) {
    if (message_value.kind != ValueKind::kMessage)
        return;
    if (root_.kind != ValueKind::kMessage) {
        root_.kind = ValueKind::kMessage;
        root_.fields.clear();
    }
    for (auto& [tag, val] : message_value.fields) {
        Value* old_ptr = nullptr;
        auto it = root_.fields.find(tag);
        Value old_val;
        if (it != root_.fields.end()) {
            old_val = std::move(it->second);
            old_ptr = &old_val;
        }
        root_.fields[tag] = std::move(val);
        notify_path({tag}, old_ptr, root_.fields[tag]);
    }
}

void StateTree::notify_path(const std::vector<std::uint32_t>& path, const Value* old_ptr,
                            const Value& new_v) {
    std::vector<WatchId> matching;
    for (const auto& [id, entry] : watches_) {
        if (entry.path == path)
            matching.push_back(id);
    }
    for (WatchId id : matching) {
        auto it = watches_.find(id);
        if (it != watches_.end())
            it->second.fn(old_ptr, new_v);
    }
}

Value* StateTree::navigate_mut(Value* cur, const std::vector<std::uint32_t>& path,
                               std::size_t depth) {
    if (!cur)
        return nullptr;
    if (depth >= path.size())
        return cur;
    if (cur->kind != ValueKind::kMessage)
        cur->fields.clear();
    cur->kind = ValueKind::kMessage;

    std::uint32_t tag = path[depth];
    auto it = cur->fields.find(tag);
    if (it == cur->fields.end()) {
        Value nested;
        nested.kind = ValueKind::kMessage;
        it = cur->fields.emplace(tag, std::move(nested)).first;
    }
    return navigate_mut(&it->second, path, depth + 1);
}

const Value* StateTree::navigate_const(const Value* cur, const std::vector<std::uint32_t>& path,
                                       std::size_t depth) {
    if (!cur)
        return nullptr;
    if (depth >= path.size())
        return cur;
    if (cur->kind != ValueKind::kMessage)
        return nullptr;
    auto it = cur->fields.find(path[depth]);
    if (it == cur->fields.end())
        return nullptr;
    return navigate_const(&it->second, path, depth + 1);
}

const Value* StateTree::get_at_path(const std::vector<std::uint32_t>& path) const {
    return navigate_const(&root_, path, 0);
}

bool StateTree::set_at_path(const std::vector<std::uint32_t>& path, Value leaf) {
    if (path.empty()) {
        Value old = std::move(root_);
        root_ = std::move(leaf);
        notify_path({}, &old, root_);
        return true;
    }

    const Value* prev = get_at_path(path);
    Value old_val;
    const Value* old_ptr = nullptr;
    if (prev) {
        old_val = *prev;
        old_ptr = &old_val;
    }

    Value* target = navigate_mut(&root_, path, 0);
    if (!target)
        return false;

    *target = std::move(leaf);
    notify_path(path, old_ptr, *target);
    return true;
}

} // namespace proto_automations
