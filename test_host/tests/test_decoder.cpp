#include <catch2/catch_test_macros.hpp>

#include "proto_automations/decoder.hpp"

#include "test_helpers.hpp"

using namespace proto_automations;

TEST_CASE("Decoder skips unknown tags") {
    DecoderTable tab;
    MessageDesc md;
    md.id = 1;
    FieldDesc f1{};
    f1.tag = 1;
    f1.kind = ScalarKindWire::kInt64;
    f1.repeated = false;
    md.fields.push_back(f1);
    tab.add_message(md);

    std::vector<std::uint8_t> wire;
    test::append_tag(wire, 99, 0); // unknown varint
    test::append_varint(wire, 123);
    test::append_tag(wire, 1, 0); // known int64 42
    test::append_varint(wire, 42);

    Decoder dec;
    Value root;
    std::string err;
    REQUIRE(dec.decode_root(tab, 1, wire.data(), wire.size(), root, err));
    REQUIRE(err.empty());
    REQUIRE(root.kind == ValueKind::kMessage);
    REQUIRE(root.fields.count(1));
    REQUIRE(root.fields.at(1).kind == ValueKind::kInt64);
    REQUIRE(root.fields.at(1).i64 == 42);
}
