#include <array>
#include <cstdint>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/NodeSelection.hpp"

using namespace Rellu;

namespace {
  NodeId make_id(int number) {
    auto bytes = std::array<std::uint8_t, NodeId::SIZE>();
    bytes[0] = static_cast<std::uint8_t>(number % 256);
    bytes[1] = static_cast<std::uint8_t>(number / 256);
    return NodeId(bytes);
  }
}

TEST_SUITE("NodeSelection") {
  TEST_CASE("order") {
    for(auto count : {10, 5000}) {
      auto ids = std::vector<NodeId>();
      auto expected = std::vector<NodeId>();
      for(auto i = 1; i <= count; ++i) {
        ids.push_back(make_id(i));
        if(i % 2 == 0) {
          expected.push_back(ids.back());
        }
      }
      auto selection = select_nodes(ids, [] (const auto& id) {
        return id.get_bytes()[0] % 2 == 0;
      });
      REQUIRE(selection == expected);
    }
  }
}
