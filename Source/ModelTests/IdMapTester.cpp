#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Model/IdMap.hpp"

using namespace Rellu;

TEST_SUITE("IdMap") {
  TEST_CASE("empty_map") {
    auto map = IdMap<int>();
    auto id = generate_node_id();
    REQUIRE(map.empty());
    REQUIRE(map.size() == 0);
    REQUIRE(!map.contains(id));
    REQUIRE(map.find(id) == map.end());
    REQUIRE_THROWS_AS(map.at(id), std::out_of_range);
    REQUIRE(map.erase(id) == 0);
    REQUIRE(map.begin() == map.end());
  }

  TEST_CASE("nil_id") {
    auto map = IdMap<int>();
    REQUIRE(map.emplace(NodeId(), 3).second);
    REQUIRE(map.contains(NodeId()));
    REQUIRE(map.find(NodeId())->second == 3);
    REQUIRE(map.erase(NodeId()) == 1);
    REQUIRE(!map.contains(NodeId()));
  }

  TEST_CASE("entries") {
    auto ids = std::vector<NodeId>();
    auto map = IdMap<int>();
    auto expected = std::unordered_map<NodeId, int>();
    auto require_equal = [&] {
      REQUIRE(map.size() == expected.size());
      for(auto& id : ids) {
        auto entry = map.find(id);
        auto value = expected.find(id);
        REQUIRE((entry == map.end()) == (value == expected.end()));
        if(value != expected.end()) {
          REQUIRE(entry->first == id);
          REQUIRE(entry->second == value->second);
        }
      }
      REQUIRE(std::ranges::all_of(map, [&] (const auto& entry) {
        return expected.at(entry.first) == entry.second;
      }));
    };
    for(auto i = 0; i != 1000; ++i) {
      ids.push_back(generate_node_id());
      auto [entry, is_added] = map.emplace(ids.back(), i);
      REQUIRE(is_added);
      REQUIRE(entry->second == i);
      expected.emplace(ids.back(), i);
    }
    require_equal();
    auto [entry, is_added] = map.emplace(ids[5], 12);
    REQUIRE(!is_added);
    REQUIRE(entry->second == 5);
    REQUIRE(map.at(ids[5]) == 5);
    map.insert_or_assign(ids[5], 12);
    expected[ids[5]] = 12;
    for(auto i = std::size_t(0); i < ids.size(); i += 3) {
      REQUIRE(map.erase(ids[i]) == 1);
      REQUIRE(map.erase(ids[i]) == 0);
      expected.erase(ids[i]);
    }
    require_equal();
    for(auto i = std::size_t(0); i < ids.size(); i += 2) {
      map[ids[i]] += 7;
      expected[ids[i]] += 7;
    }
    require_equal();
    map.reserve(5000);
    require_equal();
  }
}
