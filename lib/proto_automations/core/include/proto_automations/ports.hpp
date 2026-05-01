#pragma once

#include <cstddef>
#include <cstdint>

namespace proto_automations {

struct Value;

struct IClock {
    virtual ~IClock() = default;
    virtual std::uint64_t now_ms() const = 0;
};

class IHandlerRegistry {
public:
    virtual ~IHandlerRegistry() = default;
    /** Return false if handler name unknown (engine may ignore or log). */
    virtual bool call(const char* name, const Value* args, std::size_t arg_count) = 0;
};

class IEmitSink {
public:
    virtual ~IEmitSink() = default;
    virtual void emit(std::uint32_t message_id, const std::uint8_t* data, std::size_t len) = 0;
};

} // namespace proto_automations
