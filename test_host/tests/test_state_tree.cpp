#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "proto_automations/state_tree.hpp"

using namespace proto_automations;

TEST_CASE("StateTree path set/get") {
    StateTree st;
    REQUIRE(st.get_at_path({10, 20}) == nullptr);
    REQUIRE(st.set_at_path({10, 20}, Value::Double(1.25)));
    const Value* p = st.get_at_path({10, 20});
    REQUIRE(p);
    REQUIRE(p->kind == ValueKind::kDouble);
    REQUIRE(p->d == Catch::Approx(1.25));
}
