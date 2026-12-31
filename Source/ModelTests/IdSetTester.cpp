#include <unordered_set>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Model/IdSet.hpp"

using namespace Rellu;

TEST_SUITE("IdSet") {
  TEST_CASE("nil_id") {
    auto set = IdSet();
    REQUIRE(!set.contains(NodeId()));
    REQUIRE(set.insert(NodeId()));
    REQUIRE(!set.insert(NodeId()));
    REQUIRE(set.contains(NodeId()));
    REQUIRE(set.get_size() == 0);
  }

  TEST_CASE("ids") {
    auto ids = std::vector<NodeId>();
    auto set = IdSet();
    for(auto i = 0; i != 1000; ++i) {
      ids.push_back(generate_node_id());
      REQUIRE(!set.contains(ids.back()));
      REQUIRE(set.insert(ids.back()));
      REQUIRE(!set.insert(ids.back()));
    }
    REQUIRE(set.get_size() == ids.size());
    set.reserve(4000);
    for(auto& id : ids) {
      REQUIRE(set.contains(id));
    }
    REQUIRE(!set.contains(generate_node_id()));
    auto found = std::unordered_set<NodeId>();
    set.for_each([&] (const auto& id) {
      found.insert(id);
    });
    REQUIRE(found == std::unordered_set<NodeId>(ids.begin(), ids.end()));
    auto copy = IdSet(ids.begin(), ids.end());
    REQUIRE(copy.get_size() == ids.size());
  }
}
