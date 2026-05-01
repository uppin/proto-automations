#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "proto_automations/value.hpp"

using namespace proto_automations;

TEST_CASE("Value equality and coercion") {
    REQUIRE(Value::Int64(3).as_bool());
    REQUIRE_FALSE(Value::Int64(0).as_bool());
    REQUIRE(Value::Double(2.5).as_number() == Catch::Approx(2.5));
    REQUIRE(Value::String("hi") == Value::String("hi"));
}
