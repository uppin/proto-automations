#pragma once

#include "proto_automations/value.hpp"

#include <cstdint>
#include <deque>
#include <utility>
#include <variant>
#include <vector>

namespace proto_automations {

struct MessageTask {
    std::uint32_t msg_id;
    std::vector<std::uint8_t> payload;
};

struct SetValueTask {
    std::vector<std::uint32_t> path;
    Value val;
};

struct SetValuesTask {
    std::vector<std::pair<std::vector<std::uint32_t>, Value>> assignments;
};

struct TickTask {};

using Task = std::variant<MessageTask, SetValueTask, SetValuesTask, TickTask>;

class ITaskQueue {
public:
    virtual ~ITaskQueue() = default;
    virtual void enqueue(Task task) = 0;
    virtual bool empty() const = 0;
    virtual Task dequeue() = 0;
};

class InMemoryTaskQueue : public ITaskQueue {
public:
    void enqueue(Task task) override { tasks_.push_back(std::move(task)); }
    bool empty() const override { return tasks_.empty(); }
    Task dequeue() override {
        Task t = std::move(tasks_.front());
        tasks_.pop_front();
        return t;
    }

private:
    std::deque<Task> tasks_;
};

} // namespace proto_automations
