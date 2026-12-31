#include <random>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Model/SyncMap.hpp"

using namespace Rellu;

namespace {
  NodeId make_id(int value) {
    auto bytes = std::array<std::uint8_t, NodeId::SIZE>();
    bytes[0] = static_cast<std::uint8_t>(value * 37 % 256);
    bytes[14] = static_cast<std::uint8_t>(value / 256);
    bytes[15] = static_cast<std::uint8_t>(value % 256);
    return NodeId(bytes);
  }

  SyncMap make_map(int count) {
    auto map = SyncMap();
    for(auto i = 0; i != count; ++i) {
      map.emplace(make_id(i), make_id(i + 10000));
    }
    return map;
  }
}

TEST_SUITE("SyncMap") {
  TEST_CASE("find") {
    auto map = make_map(1000);
    REQUIRE(map.size() == 1000);
    REQUIRE(map.find(make_id(731))->first == make_id(731));
    REQUIRE(map.at(make_id(731)) == make_id(10731));
    REQUIRE(map.contains(make_id(0)));
    REQUIRE(!map.contains(make_id(1000)));
    REQUIRE(map.find(make_id(1000)) == map.end());
    REQUIRE_THROWS_AS(map.at(make_id(1000)), std::out_of_range);
    auto empty = SyncMap();
    REQUIRE(empty.empty());
    REQUIRE(empty.begin() == empty.end());
    REQUIRE(empty.find(make_id(1)) == empty.end());
  }

  TEST_CASE("emplace") {
    auto map = make_map(3);
    auto [kept, is_kept_added] = map.emplace(make_id(1), make_id(5));
    REQUIRE(!is_kept_added);
    REQUIRE(kept->second == make_id(10001));
    auto [replaced, is_replaced_added] =
      map.insert_or_assign(make_id(1), make_id(5));
    REQUIRE(!is_replaced_added);
    REQUIRE(replaced->second == make_id(5));
    REQUIRE(map.emplace(make_id(7), make_id(8)).second);
    REQUIRE(map.size() == 4);
  }

  TEST_CASE("matches_a_map_after_random_edits") {
    auto random = std::mt19937(7);
    auto map = SyncMap();
    auto expected = std::map<NodeId, NodeId>();
    auto kept = std::vector<
      std::pair<SyncMap, std::map<NodeId, NodeId>>>();
    for(auto i = 0; i != 20000; ++i) {
      auto id = make_id(static_cast<int>(random() % 3000));
      auto source = make_id(static_cast<int>(random() % 3000));
      auto kind = random() % 100;
      if(kind < 35) {
        REQUIRE(map.emplace(id, source).second ==
          expected.emplace(id, source).second);
      } else if(kind < 60) {
        REQUIRE(map.insert_or_assign(id, source).second ==
          expected.insert_or_assign(id, source).second);
      } else if(kind < 99) {
        REQUIRE(map.erase(id) == expected.erase(id));
      } else {
        auto is_erased = [&] (const auto& entry) {
          return entry.second < source && entry.first < id;
        };
        REQUIRE(
          erase_if(map, is_erased) == std::erase_if(expected, is_erased));
      }
      REQUIRE(map.size() == expected.size());
      if(i % 500 == 0) {
        kept.emplace_back(map, expected);
      }
    }
    REQUIRE(map == expected);
    for(auto& entry : kept) {
      REQUIRE(entry.first == entry.second);
      auto changes = std::vector<SyncMap::Entry>();
      map.for_each_change(entry.first, [&] (const auto& change) {
        changes.push_back(change);
      });
      auto expected_changes = std::vector<SyncMap::Entry>();
      for(auto& change : expected) {
        auto previous = entry.second.find(change.first);
        if(previous == entry.second.end() ||
            previous->second != change.second) {
          expected_changes.push_back(change);
        }
      }
      REQUIRE(changes == expected_changes);
      REQUIRE((map == entry.first) == (expected == entry.second));
    }
    REQUIRE(SyncMap(expected) == map);
  }

  TEST_CASE("clear") {
    auto map = make_map(300);
    auto copy = map;
    map.clear();
    REQUIRE(map.empty());
    REQUIRE(copy.size() == 300);
    REQUIRE(map != copy);
  }
}
