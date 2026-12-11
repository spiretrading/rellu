#include <doctest/doctest.h>
#include "Rellu/Io/XdWriter.hpp"
#include "Rellu/Model/Transaction.hpp"
#include "XdTestPackage.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  NodeId id(const char* text) {
    return *parse_node_id(text);
  }

  const auto COMPONENT_ID = id("d631c702-7e61-4081-a819-f8a7b1f06234");
  const auto MASTER_ID = id("14d2fae5-9fa1-42b6-8318-615fabb5ff28");
  const auto STATE_ID = id("39ddf6a0-4f57-463a-b655-c8b5eba46177");
  const auto MASTER_SHAPE_ID = id("f18b6781-d8cc-429d-888f-bb4f3f9e0da7");
  const auto STATE_SHAPE_ID = id("1269c890-0c9e-4247-8f88-f6a6ab6a2d21");
  const auto INSTANCE_ID = id("345b49ae-25ab-4510-8001-2278ccf9c1bc");
  const auto INSTANCE_SHAPE_ID = id("c940ed89-d252-42cc-a4e5-b534fe0c9979");
  const auto INSTANCE_STATE_ID = id("6aa68cb5-302d-4233-a3a8-6dd498552b5a");
  const auto DEFAULT_ID = id("225db36e-d0a8-4044-abe7-706c74ffdaa9");
  const auto REMOVED_ID = id("1eed2b25-c194-40b8-95c6-ee825a833333");

  XdTestPackage make_package() {
    auto package = XdTestPackage();
    package.m_resources = parse_json(R"({"symbols": [{"type": "group",
      "name": "Button", "id": "14d2fae5-9fa1-42b6-8318-615fabb5ff28",
      "meta": {"ux": {"symbolId": "d631c702-7e61-4081-a819-f8a7b1f06234",
      "width": 143, "height": 26, "componentType": "componentNoBounds",
      "modTime": 1, "stateId": "d631c702-7e61-4081-a819-f8a7b1f06234",
      "linkedElementRef": "library", "resolvedRefName": "Layout",
      "linkedElementLastModified": 1688052553040,
      "assetGroupData": {"g1": "an"},
      "states": [{"type": "group", "name": "Hover State",
      "id": "39ddf6a0-4f57-463a-b655-c8b5eba46177", "meta": {"ux": {
      "symbolId": "d631c702-7e61-4081-a819-f8a7b1f06234", "width": 143,
      "height": 26, "componentType": "componentNoBounds",
      "symbolPaddingRight": 8, "symbolPaddingLeft": -3,
      "stateId": "39ddf6a0-4f57-463a-b655-c8b5eba46177", "syncMap": {
      "f18b6781-d8cc-429d-888f-bb4f3f9e0da7":
      "1269c890-0c9e-4247-8f88-f6a6ab6a2d21"}, "symbolOverrides": {
      "removedGuids": ["1eed2b25-c194-40b8-95c6-ee825a833333"]}}},
      "group": {"children": [{"type": "shape",
      "id": "1269c890-0c9e-4247-8f88-f6a6ab6a2d21", "meta": {"ux": {
      "symbolOverrides": {"propertyNames": ["fill"]}}}, "shape": {
      "type": "rect", "x": 0, "y": 0, "width": 143, "height": 26}}]}}]}},
      "group": {"children": [{"type": "shape",
      "id": "f18b6781-d8cc-429d-888f-bb4f3f9e0da7", "shape": {"type": "rect",
      "x": 0, "y": 0, "width": 143, "height": 26}}]}}]})");
    package.m_pasteboard = parse_json_array(R"([{"type": "group",
      "id": "345b49ae-25ab-4510-8001-2278ccf9c1bc", "meta": {"ux": {
      "symbolId": "d631c702-7e61-4081-a819-f8a7b1f06234", "width": 26,
      "height": 20, "componentType": "componentNoBounds",
      "symbolPaddingTop": 1, "symbolPaddingBottom": 2.5,
      "stateId": "39ddf6a0-4f57-463a-b655-c8b5eba46177",
      "linkedElementRef": "library", "isCustomNameInherited": true,
      "syncMap": {"f18b6781-d8cc-429d-888f-bb4f3f9e0da7":
      "c940ed89-d252-42cc-a4e5-b534fe0c9979"}, "symbolOverrides": {
      "propertyNames": ["width"], "reorderedGuids": {
      "c940ed89-d252-42cc-a4e5-b534fe0c9979":
      "1eed2b25-c194-40b8-95c6-ee825a833333"}}, "states": [{"type": "group",
      "name": "Hover State", "id": "6aa68cb5-302d-4233-a3a8-6dd498552b5a",
      "meta": {"ux": {"symbolId": "d631c702-7e61-4081-a819-f8a7b1f06234",
      "stateId": "39ddf6a0-4f57-463a-b655-c8b5eba46177", "width": 26,
      "height": 20, "syncMap": {}}}}]}},
      "group": {"children": [{"type": "shape",
      "id": "c940ed89-d252-42cc-a4e5-b534fe0c9979", "meta": {"ux": {
      "symbolOverrides": {"propertyNames": ["fill", "stroke"]}}}, "shape": {
      "type": "rect", "x": 0, "y": 0, "width": 26, "height": 20}}]}},
      {"type": "group", "id": "225db36e-d0a8-4044-abe7-706c74ffdaa9",
      "meta": {"ux": {"symbolId": "d631c702-7e61-4081-a819-f8a7b1f06234",
      "stateId": "d631c702-7e61-4081-a819-f8a7b1f06234",
      "symbolOverrides": null}}},
      {"type": "group", "id": "9d8aedae-2c61-4929-b5c8-90430c38cbc8",
      "meta": {"ux": {"symbolOverrides": {"propertyNames": ["fill"]}}}}])");
    return package;
  }
}

TEST_SUITE("ComponentImporter") {
  TEST_CASE("stale_overrides") {
    auto stale = id("9d8aedae-2c61-4929-b5c8-90430c38cbc8");
    auto document = Document();
    import_package(make_package(), document);
    auto kept = Document();
    import_package(write_xd(document), kept);
    REQUIRE(!kept.get(INSTANCE_ID).get_group()->m_component_instance->
      m_overrides.m_properties.contains(stale));
    {
      auto transaction = Transaction(document);
      transaction.move(stale, INSTANCE_ID, 1);
      transaction.commit();
    }
    auto reopened = Document();
    import_package(write_xd(document), reopened);
    REQUIRE(reopened.get(stale).m_parent == INSTANCE_ID);
    REQUIRE(!reopened.get(INSTANCE_ID).get_group()->m_component_instance->
      m_overrides.m_properties.contains(stale));
  }

  TEST_CASE("nested_overrides") {
    auto package = XdTestPackage();
    package.m_resources = parse_json(R"({"symbols": [{"type": "group",
      "name": "Inner", "id": "00000000-0000-0000-0000-0000000000a1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c1",
      "width": 10, "height": 10}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000a2", "shape": {"type": "rect",
      "x": 0, "y": 0, "width": 10, "height": 10}}]}},
      {"type": "group", "name": "Outer",
      "id": "00000000-0000-0000-0000-0000000000b1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c2",
      "width": 10, "height": 10}},
      "group": {"children": [{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000b2", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c1", "width": 10,
      "height": 10, "syncMap": {"00000000-0000-0000-0000-0000000000a2":
      "00000000-0000-0000-0000-0000000000b3"}}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000b3", "shape": {"type": "rect",
      "x": 0, "y": 0, "width": 10, "height": 10}}]}}]}}]})");
    package.m_pasteboard = parse_json_array(R"([{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000d1", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c2", "width": 10,
      "height": 10, "syncMap": {"00000000-0000-0000-0000-0000000000b2":
      "00000000-0000-0000-0000-0000000000d2",
      "00000000-0000-0000-0000-0000000000b3":
      "00000000-0000-0000-0000-0000000000d3"}}},
      "group": {"children": [{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000d2", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c1", "width": 10,
      "height": 10, "syncMap": {"00000000-0000-0000-0000-0000000000a2":
      "00000000-0000-0000-0000-0000000000d3"},
      "symbolOverrides": {"propertyNames": ["stateId"]}}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000d3", "meta": {"ux": {
      "symbolOverrides": {"propertyNames": ["fill"]}}},
      "shape": {"type": "rect", "x": 0, "y": 0, "width": 10,
      "height": 10}}]}}]}}])");
    auto document = Document();
    import_package(package, document);
    auto outer = id("00000000-0000-0000-0000-0000000000d1");
    auto nested = id("00000000-0000-0000-0000-0000000000d2");
    auto shape = id("00000000-0000-0000-0000-0000000000d3");
    auto& outer_properties = document.get(outer).get_group()->
      m_component_instance->m_overrides.m_properties;
    REQUIRE(outer_properties.at(nested) ==
      std::vector<std::string>({"stateId"}));
    REQUIRE(outer_properties.at(shape) == std::vector<std::string>({"fill"}));
    auto& nested_properties = document.get(nested).get_group()->
      m_component_instance->m_overrides.m_properties;
    REQUIRE(nested_properties.at(nested) ==
      std::vector<std::string>({"stateId"}));
    REQUIRE(nested_properties.at(shape) == std::vector<std::string>({"fill"}));
  }

  TEST_CASE("nested_main") {
    auto package = XdTestPackage();
    package.m_resources = parse_json(R"({"symbols": [{"type": "group",
      "name": "Inner", "id": "00000000-0000-0000-0000-0000000000a1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c1",
      "width": 10, "height": 10}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000a2", "shape": {"type": "rect",
      "x": 0, "y": 0, "width": 10, "height": 10}}]}},
      {"type": "group", "name": "Outer",
      "id": "00000000-0000-0000-0000-0000000000b1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c2",
      "width": 10, "height": 10}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000b3", "shape": {"type": "rect",
      "x": 0, "y": 0, "width": 10, "height": 10}}]}}]})");
    package.m_pasteboard = parse_json_array(R"([{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000d1", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c2", "width": 10,
      "height": 10, "syncMap": {"00000000-0000-0000-0000-0000000000b3":
      "00000000-0000-0000-0000-0000000000d3"},
      "symbolOverrides": {"addedGuids": [
      "00000000-0000-0000-0000-0000000000d2"]}}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000d3", "shape": {"type": "rect",
      "x": 0, "y": 0, "width": 10, "height": 10}}, {"type": "group",
      "id": "00000000-0000-0000-0000-0000000000d2", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c1", "width": 10,
      "height": 10, "isMaster": true, "syncMap": {
      "00000000-0000-0000-0000-0000000000a2":
      "00000000-0000-0000-0000-0000000000d4"}}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000d4", "shape": {"type": "rect",
      "x": 0, "y": 0, "width": 10, "height": 10}}]}}]}},
      {"type": "group", "id": "00000000-0000-0000-0000-0000000000e1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c2",
      "width": 10, "height": 10, "isMaster": true, "syncMap": {
      "00000000-0000-0000-0000-0000000000b3":
      "00000000-0000-0000-0000-0000000000e3"}}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000e3", "shape": {"type": "rect",
      "x": 0, "y": 0, "width": 10, "height": 10}}]}}])");
    auto document = Document();
    import_package(package, document);
    auto is_main = [&] (const NodeId& id) {
      return document.get(id).get_group()->m_component_instance->m_is_main;
    };
    REQUIRE(!is_main(id("00000000-0000-0000-0000-0000000000d2")));
    REQUIRE(is_main(id("00000000-0000-0000-0000-0000000000e1")));
  }

  TEST_CASE("repaired_references") {
    auto package = XdTestPackage();
    package.m_resources = parse_json(R"({"symbols": [{"type": "group",
      "name": "Inner", "id": "00000000-0000-0000-0000-0000000000a1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c1",
      "width": 10, "height": 10}},
      "group": {"children": [{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000a2", "group": {"children": [
      {"type": "shape", "id": "00000000-0000-0000-0000-0000000000a3",
      "shape": {"type": "rect", "x": 0, "y": 0, "width": 10,
      "height": 10}}]}}]}},
      {"type": "group", "name": "Outer",
      "id": "00000000-0000-0000-0000-0000000000b1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c2",
      "width": 10, "height": 10}},
      "group": {"children": [{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000b2", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c1", "width": 10,
      "height": 10, "syncMap": {"00000000-0000-0000-0000-0000000000a2":
      "00000000-0000-0000-0000-0000000000b3"}}},
      "group": {"children": [{"type": "syncRef",
      "guid": "00000000-0000-0000-0000-0000000000b3",
      "syncSourceGuid": "00000000-0000-0000-0000-0000000000a2"}]}}]}}]})");
    package.m_pasteboard = parse_json_array(R"([{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000d1", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c2", "width": 10,
      "height": 10, "syncMap": {"00000000-0000-0000-0000-0000000000b2":
      "00000000-0000-0000-0000-0000000000d2"}}},
      "group": {"children": [{"type": "syncRef",
      "guid": "00000000-0000-0000-0000-0000000000d2",
      "syncSourceGuid": "00000000-0000-0000-0000-0000000000b2"}]}}])");
    auto document = Document();
    import_package(package, document);
    auto glyphs = id("00000000-0000-0000-0000-0000000000b3");
    REQUIRE(document.get(glyphs).get_group());
    REQUIRE(document.get(document.get(glyphs).m_children.front()).get_shape());
    auto& instance = document.get(id("00000000-0000-0000-0000-0000000000d1"));
    REQUIRE(instance.m_children.size() == 1);
    auto& nested = document.get(instance.m_children.front());
    REQUIRE(nested.get_id() == id("00000000-0000-0000-0000-0000000000d2"));
    auto& role = *nested.get_group()->m_component_instance;
    REQUIRE(role.m_component == id("00000000-0000-0000-0000-0000000000c1"));
    auto& copy = document.get(nested.m_children.front());
    REQUIRE(copy.get_reference()->m_source == glyphs);
    REQUIRE(copy.get_reference()->m_has_children);
    REQUIRE(copy.m_children.size() == 1);
    REQUIRE(role.m_sync_map == std::map<NodeId, NodeId>({
      {copy.get_id(), glyphs}, {copy.m_children.front(),
        document.get(glyphs).m_children.front()}}));
  }

  TEST_CASE("missing_sources") {
    auto package = XdTestPackage();
    package.m_resources = parse_json(R"({"symbols": [{"type": "group",
      "name": "Card", "id": "00000000-0000-0000-0000-0000000000a1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c1",
      "width": 10, "height": 10}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000a2",
      "shape": {"type": "rect", "x": 0, "y": 0, "width": 10,
      "height": 10}}]}}]})");
    package.m_pasteboard = parse_json_array(R"([{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000d1", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c1", "width": 10,
      "height": 10, "syncMap": {"00000000-0000-0000-0000-0000000000a2":
      "00000000-0000-0000-0000-0000000000d2",
      "00000000-0000-0000-0000-0000000000a3":
      "00000000-0000-0000-0000-0000000000d3"}}},
      "group": {"children": [{"type": "syncRef",
      "guid": "00000000-0000-0000-0000-0000000000d2",
      "syncSourceGuid": "00000000-0000-0000-0000-0000000000a2"},
      {"type": "syncRef", "guid": "00000000-0000-0000-0000-0000000000d3",
      "syncSourceGuid": "00000000-0000-0000-0000-0000000000a3",
      "group": {"children": [{"type": "syncRef",
      "guid": "00000000-0000-0000-0000-0000000000d4",
      "syncSourceGuid": "00000000-0000-0000-0000-0000000000a4"}]}}]}}])");
    auto document = Document();
    auto report = import_package(package, document);
    auto& instance = document.get(id("00000000-0000-0000-0000-0000000000d1"));
    auto layer = id("00000000-0000-0000-0000-0000000000d2");
    REQUIRE(instance.m_children == std::vector{layer});
    REQUIRE(instance.get_group()->m_component_instance->m_sync_map ==
      std::map<NodeId, NodeId>(
        {{layer, id("00000000-0000-0000-0000-0000000000a2")}}));
    REQUIRE(!document.find(id("00000000-0000-0000-0000-0000000000d3")));
    REQUIRE(!report.m_warnings.empty());
  }

  TEST_CASE("added_instance_overrides") {
    auto package = XdTestPackage();
    package.m_resources = parse_json(R"({"symbols": [{"type": "group",
      "name": "Inner", "id": "00000000-0000-0000-0000-0000000000a1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c1",
      "width": 10, "height": 10}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000a2", "shape": {"type": "rect",
      "x": 0, "y": 0, "width": 10, "height": 10}}]}},
      {"type": "group", "name": "Outer",
      "id": "00000000-0000-0000-0000-0000000000b1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c2",
      "width": 10, "height": 10}}, "group": {"children": []}}]})");
    package.m_pasteboard = parse_json_array(R"([{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000d1", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c2", "width": 10,
      "height": 10, "syncMap": {}, "symbolOverrides": {"addedGuids":
      ["00000000-0000-0000-0000-0000000000d2"]}}},
      "group": {"children": [{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000d2", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c1", "width": 10,
      "height": 10, "syncMap": {"00000000-0000-0000-0000-0000000000a2":
      "00000000-0000-0000-0000-0000000000d3"},
      "symbolOverrides": {"propertyNames": ["opacity"]}}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000d3", "meta": {"ux": {
      "symbolOverrides": {"propertyNames": ["fill"]}}},
      "shape": {"type": "rect", "x": 0, "y": 0, "width": 10,
      "height": 10}}]}}]}}])");
    auto document = Document();
    import_package(package, document);
    REQUIRE(document.get(id("00000000-0000-0000-0000-0000000000d1")).
      get_group()->m_component_instance->m_overrides.m_properties.empty());
    REQUIRE(document.get(id("00000000-0000-0000-0000-0000000000d2")).
      get_group()->m_component_instance->m_overrides.m_properties.size() == 2);
  }

  TEST_CASE("mirrored_added_layer_overrides") {
    auto package = XdTestPackage();
    package.m_resources = parse_json(R"({"symbols": [{"type": "group",
      "name": "Inner", "id": "00000000-0000-0000-0000-0000000000a1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c1",
      "width": 10, "height": 10}},
      "group": {"children": []}},
      {"type": "group", "name": "Outer",
      "id": "00000000-0000-0000-0000-0000000000b1",
      "meta": {"ux": {"symbolId": "00000000-0000-0000-0000-0000000000c2",
      "width": 10, "height": 10}}, "group": {"children": [{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000b2", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c1", "width": 10,
      "height": 10, "syncMap": {}, "symbolOverrides": {"addedGuids":
      ["00000000-0000-0000-0000-0000000000b3"]}}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000b3", "shape": {"type": "rect",
      "x": 0, "y": 0, "width": 10, "height": 10}}]}}]}}]})");
    package.m_pasteboard = parse_json_array(R"([{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000d1", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c2", "width": 10,
      "height": 10, "syncMap": {"00000000-0000-0000-0000-0000000000b2":
      "00000000-0000-0000-0000-0000000000d2"}}},
      "group": {"children": [{"type": "group",
      "id": "00000000-0000-0000-0000-0000000000d2", "meta": {"ux": {
      "symbolId": "00000000-0000-0000-0000-0000000000c1", "width": 10,
      "height": 10, "syncMap": {"00000000-0000-0000-0000-0000000000b3":
      "00000000-0000-0000-0000-0000000000d3"}, "symbolOverrides": {
      "addedGuids": ["00000000-0000-0000-0000-0000000000d3"]}}},
      "group": {"children": [{"type": "shape",
      "id": "00000000-0000-0000-0000-0000000000d3", "meta": {"ux": {
      "symbolOverrides": {"propertyNames": ["fill"]}}},
      "shape": {"type": "rect", "x": 0, "y": 0, "width": 10,
      "height": 10}}]}}]}}])");
    auto document = Document();
    import_package(package, document);
    for(auto instance : {"00000000-0000-0000-0000-0000000000d1",
        "00000000-0000-0000-0000-0000000000d2"}) {
      auto& overrides = document.get(id(instance)).get_group()->
        m_component_instance->m_overrides;
      REQUIRE(overrides.m_properties ==
        std::map<NodeId, std::vector<std::string>>(
          {{id("00000000-0000-0000-0000-0000000000d3"), {"fill"}}}));
    }
  }

  TEST_CASE("component") {
    auto document = Document();
    auto report = import_package(make_package(), document);
    REQUIRE(report.m_unconsumed.empty());
    REQUIRE(report.m_warnings.empty());
    auto& components = document.get_resources().m_components;
    REQUIRE(components.size() == 1);
    auto& component = components.at(COMPONENT_ID);
    REQUIRE(component.m_name == "Button");
    REQUIRE(component.m_master == MASTER_ID);
    REQUIRE(component.m_default_state == COMPONENT_ID);
    REQUIRE(component.m_link ==
      ComponentLink("library", "Layout", 1688052553040));
    REQUIRE(component.m_placements ==
      std::vector<AssetPlacement>({AssetPlacement("g1", "an")}));
    REQUIRE(!document.is_on_canvas(MASTER_ID));
    REQUIRE(document.get_children(MASTER_ID) ==
      std::vector<NodeId>({MASTER_SHAPE_ID}));
    REQUIRE(component.m_states.size() == 1);
    auto& state = component.m_states.front();
    REQUIRE(state.m_id == STATE_ID);
    REQUIRE(state.m_name == "Hover State");
    REQUIRE(state.m_tree == STATE_ID);
    REQUIRE(state.m_size == Size(143, 26));
    REQUIRE(state.m_overflow == Margins(0, 8, 0, -3));
    REQUIRE(state.m_sync_map ==
      std::map<NodeId, NodeId>({{STATE_SHAPE_ID, MASTER_SHAPE_ID}}));
    REQUIRE(state.m_overrides.m_removed == std::vector<NodeId>({REMOVED_ID}));
    REQUIRE(state.m_overrides.m_properties ==
      std::map<NodeId, std::vector<std::string>>({{STATE_SHAPE_ID,
      {"fill"}}}));
    REQUIRE(document.get_children(STATE_ID) ==
      std::vector<NodeId>({STATE_SHAPE_ID}));
  }

  TEST_CASE("instance") {
    auto document = Document();
    import_package(make_package(), document);
    auto& instance =
      *document.get(INSTANCE_ID).get_group()->m_component_instance;
    REQUIRE(instance.m_component == COMPONENT_ID);
    REQUIRE(instance.m_state == STATE_ID);
    REQUIRE(instance.m_size == Size(26, 20));
    REQUIRE(instance.m_overflow == Margins(1, 0, 2.5, 0));
    REQUIRE(instance.m_sync_map ==
      std::map<NodeId, NodeId>({{INSTANCE_SHAPE_ID, MASTER_SHAPE_ID}}));
    REQUIRE(instance.m_overrides.m_reordered ==
      std::map<NodeId, NodeId>({{INSTANCE_SHAPE_ID, REMOVED_ID}}));
    REQUIRE(instance.m_overrides.m_properties ==
      std::map<NodeId, std::vector<std::string>>({{INSTANCE_ID, {"width"}},
      {INSTANCE_SHAPE_ID, {"fill", "stroke"}}}));
    REQUIRE(instance.m_states.size() == 1);
    REQUIRE(instance.m_states.front().m_id == STATE_ID);
    REQUIRE(instance.m_states.front().m_tree == INSTANCE_STATE_ID);
    REQUIRE(!document.is_on_canvas(INSTANCE_STATE_ID));
    auto& other = *document.get(DEFAULT_ID).get_group()->m_component_instance;
    REQUIRE(other.m_state.is_nil());
    REQUIRE(other.m_overrides == Overrides());
    REQUIRE(instance.m_overrides.m_owners.empty());
  }

  TEST_CASE("group_overrides") {
    auto package = make_package();
    package.m_pasteboard = parse_json_array(R"([{"type": "group",
      "id": "345b49ae-25ab-4510-8001-2278ccf9c1bc", "meta": {"ux": {
      "symbolId": "d631c702-7e61-4081-a819-f8a7b1f06234", "width": 26,
      "height": 20, "syncMap": {}, "symbolOverrides": {
      "addedGuids": ["c940ed89-d252-42cc-a4e5-b534fe0c9979"]}}},
      "group": {"children": [{"type": "shape",
      "id": "c940ed89-d252-42cc-a4e5-b534fe0c9979", "shape": {
      "type": "rect", "x": 0, "y": 0, "width": 26, "height": 20}},
      {"type": "group", "id": "9d8aedae-2c61-4929-b5c8-90430c38cbc8",
      "meta": {"ux": {"symbolOverrides": {"propertyNames": ["visible"],
      "addedGuids": ["6c2f63b5-7a43-4f0c-9f43-7c1ab1b5d2e1"],
      "removedGuids": ["1eed2b25-c194-40b8-95c6-ee825a833333"],
      "reorderedGuids": {"6c2f63b5-7a43-4f0c-9f43-7c1ab1b5d2e1":
      "f18b6781-d8cc-429d-888f-bb4f3f9e0da7"}}}}, "group": {"children": [
      {"type": "shape", "id": "6c2f63b5-7a43-4f0c-9f43-7c1ab1b5d2e1",
      "shape": {"type": "rect", "x": 0, "y": 0, "width": 1,
      "height": 1}}]}}]}}])");
    auto document = Document();
    auto report = import_package(package, document);
    REQUIRE(report.m_unconsumed.empty());
    auto group = id("9d8aedae-2c61-4929-b5c8-90430c38cbc8");
    auto added = id("6c2f63b5-7a43-4f0c-9f43-7c1ab1b5d2e1");
    auto& overrides =
      document.get(INSTANCE_ID).get_group()->m_component_instance->
        m_overrides;
    REQUIRE(overrides.m_added ==
      std::vector<NodeId>({INSTANCE_SHAPE_ID, added}));
    REQUIRE(overrides.m_removed == std::vector<NodeId>({REMOVED_ID}));
    REQUIRE(overrides.m_reordered ==
      std::map<NodeId, NodeId>({{added, MASTER_SHAPE_ID}}));
    REQUIRE(overrides.m_properties ==
      std::map<NodeId, std::vector<std::string>>({{group, {"visible"}}}));
    REQUIRE(overrides.m_owners == std::map<NodeId, NodeId>({{added, group},
      {REMOVED_ID, group}}));
  }
}
