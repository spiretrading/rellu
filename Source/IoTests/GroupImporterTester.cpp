#include <string>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Io/XdPackage.hpp"
#include "Rellu/Io/XdWriter.hpp"
#include "XdTestPackage.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  const auto GROUP_ID = *parse_node_id("5a84f6ec-cee8-485b-967e-3fcf33dfdcea");
  const auto FIRST_ID = *parse_node_id("9d8aedae-2c61-4929-b5c8-90430c38cbc8");
  const auto SECOND_ID =
    *parse_node_id("09efb50d-acb7-47a2-a45e-5017439ce00e");

  const Group& import_group(Document& document, const char* ux,
      ImportReport* report = nullptr) {
    auto result = import_nodes(std::string(R"([{"type": "group",
      "id": "5a84f6ec-cee8-485b-967e-3fcf33dfdcea", "meta": {"ux": )") + ux +
      R"(}, "group": {"children": [{"type": "shape",
      "id": "9d8aedae-2c61-4929-b5c8-90430c38cbc8",
      "meta": {"ux": {"contentStackMarginAfter": 8}}, "shape": {
      "type": "rect", "x": 0, "y": 0, "width": 10, "height": 10}},
      {"type": "syncRef", "guid": "09efb50d-acb7-47a2-a45e-5017439ce00e",
      "syncSourceGuid": "50350512-5853-40a8-9706-54c544cf26a4"}]}}])",
      document);
    if(report) {
      *report = std::move(result);
    }
    return *document.get(GROUP_ID).get_group();
  }
}

TEST_SUITE("GroupImporter") {
  TEST_CASE("children") {
    auto document = Document();
    auto& group = import_group(document, "{}");
    REQUIRE(group == Group());
    REQUIRE(document.get_children(GROUP_ID) ==
      std::vector<NodeId>({FIRST_ID, SECOND_ID}));
  }

  TEST_CASE("mask") {
    auto document = Document();
    auto report = ImportReport();
    auto& group = import_group(document, R"({"clipPathResources": {
      "type": "clipPath", "children": [{"type": "shape", "name": "Mask",
      "id": "9fac4ba0-f4aa-4529-ae35-4f279c49c1bd", "meta": {"ux": {
      "nameL10N": "SHAPE_RECTANGLE"}}, "transform": {"a": 1, "b": 0, "c": 0,
      "d": 1, "tx": 5, "ty": 6}, "style": {"fill": {"type": "solid",
      "color": {"mode": "RGB", "value": {"r": 255, "g": 0, "b": 0}}}},
      "shape": {"type": "rect", "x": 0, "y": 0, "width": 10,
      "height": 20}}]}})", &report);
    REQUIRE(report.m_unconsumed.empty());
    REQUIRE(group.m_mask);
    REQUIRE(group.m_mask->m_shapes.size() == 1);
    auto& shape = group.m_mask->m_shapes.front();
    REQUIRE(shape.m_transform == make_translation(5, 6));
    REQUIRE(shape.m_geometry == ShapeGeometry(
      RectangleShape(Rect(0, 0, 10, 20), CornerRadii(0, 0, 0, 0))));
    REQUIRE(shape.m_id ==
      *parse_node_id("9fac4ba0-f4aa-4529-ae35-4f279c49c1bd"));
    REQUIRE(shape.m_name == "Mask");
    REQUIRE(!shape.m_has_custom_name);
    REQUIRE(shape.m_style->m_fill == Fill(SolidFill(make_color(255, 0, 0))));
  }

  TEST_CASE("boolean_mask") {
    auto make_group = [] (const std::string& id, const std::string& mask,
        const std::string& children) {
      return R"({"type": "group", "id": "00000000-0000-0000-0000-)" + id +
        R"(", "meta": {"ux": {"clipPathResources": {"type": "clipPath",
        "children": [{"type": "shape", "name": "Union 1",
        "id": "00000000-0000-0000-0000-)" + mask +
        R"(", "shape": {"type": "compound", "operation": "add",
        "path": "M 0 0 L 20 0 L 20 10 L 0 10 Z", "children": [)" + children +
        R"(]}}]}}}, "group": {"children": []}})";
    };
    auto nodes = "[" + make_group("0000000000a1", "0000000000a2",
      R"({"type": "shape", "name": "Left",
      "id": "00000000-0000-0000-0000-0000000000a3", "shape": {
      "type": "rect", "x": 0, "y": 0, "width": 10, "height": 10}},
      {"type": "group", "name": "Rest",
      "id": "00000000-0000-0000-0000-0000000000a4", "transform": {"a": 1,
      "b": 0, "c": 0, "d": 1, "tx": 10, "ty": 0}, "group": {"children": [
      {"type": "shape", "name": "Right",
      "id": "00000000-0000-0000-0000-0000000000a5", "shape": {
      "type": "rect", "x": 0, "y": 0, "width": 10, "height": 10}}]}})") +
      ", " + make_group("0000000000b1", "0000000000b2",
      R"({"type": "syncRef", "guid": "00000000-0000-0000-0000-0000000000b3",
      "syncSourceGuid": "00000000-0000-0000-0000-0000000000a3",
      "transform": {"a": 1, "b": 0, "c": 0, "d": 1, "tx": 0, "ty": 4}},
      {"type": "syncRef", "guid": "00000000-0000-0000-0000-0000000000b4",
      "syncSourceGuid": "00000000-0000-0000-0000-0000000000a4"})") + "]";
    auto document = Document();
    auto report = import_nodes(nodes, document);
    REQUIRE(report.m_unconsumed.empty());
    REQUIRE(report.m_warnings.empty());
    auto get_layers = [] (const Document& document, const std::string& id) {
      return document.get(
        *parse_node_id("00000000-0000-0000-0000-" + id)).get_group()->
          m_mask->m_shapes.front().m_layers;
    };
    auto require_layers = [&] (const MaskLayers& layers) {
      auto& nodes = layers.get_nodes();
      REQUIRE(nodes.size() == 3);
      REQUIRE(nodes[0].m_header.m_name == "Left");
      REQUIRE(nodes[0].get_shape());
      REQUIRE(nodes[0].m_parent.is_nil());
      REQUIRE(nodes[1].m_header.m_name == "Rest");
      REQUIRE(nodes[1].m_header.m_transform == make_translation(10, 0));
      REQUIRE(nodes[1].m_parent.is_nil());
      REQUIRE(nodes[1].m_children == std::vector{nodes[2].get_id()});
      REQUIRE(nodes[2].m_header.m_name == "Right");
      REQUIRE(nodes[2].m_parent == nodes[1].get_id());
    };
    auto layers = get_layers(document, "0000000000a1");
    require_layers(layers);
    auto copied = get_layers(document, "0000000000b1");
    require_layers(copied);
    REQUIRE(copied.get_nodes()[0].get_id() ==
      *parse_node_id("00000000-0000-0000-0000-0000000000b3"));
    REQUIRE(copied.get_nodes()[0].m_header.m_transform ==
      make_translation(0, 4));
    REQUIRE(copied.get_nodes()[2].get_id() != layers.get_nodes()[2].get_id());
    auto reopened = Document();
    import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(get_layers(reopened, "0000000000a1") == layers);
    REQUIRE(get_layers(reopened, "0000000000b1") == copied);
    {
      auto transaction = Transaction(document);
      for(auto id : {"0000000000a1", "0000000000b1"}) {
        auto group = *parse_node_id(
          "00000000-0000-0000-0000-" + std::string(id));
        auto payload = *document.get(group).get_group();
        payload.m_mask->m_shapes.front().m_transform = make_translation(3, 0);
        transaction.replace_payload(group, std::move(payload));
      }
      transaction.commit();
    }
    auto edited = Document();
    import_xd(XdPackage(write_xd(document)), edited);
    REQUIRE(get_layers(edited, "0000000000a1") == layers);
    REQUIRE(get_layers(edited, "0000000000b1") == copied);
  }

  TEST_CASE("repeat_grid") {
    auto document = Document();
    auto& group = import_group(document, R"({"repeatGrid": {"width": 216,
      "height": 622, "paddingX": 20, "paddingY": 4, "cellWidth": 216,
      "cellHeight": 26, "columns": 1, "rows": 24}})");
    REQUIRE(group.m_repeat_grid == RepeatGrid(Size(216, 26), 20, 4, 1, 24,
      Size(216, 622)));
  }

  TEST_CASE("scroll_group") {
    auto document = Document();
    auto& group = import_group(document, R"({"scrollingType": "panning",
      "offsetX": 20, "viewportWidth": 825, "offsetY": 24,
      "viewportHeight": 494})");
    REQUIRE(group.m_scroll_group == ScrollGroup(ScrollDirection::PANNING,
      Size(825, 494), Point(20, 24)));
    auto other = Document();
    auto& vertical = import_group(other, R"({"scrollingType": "vertical",
      "viewportHeight": 260})");
    REQUIRE(vertical.m_scroll_group == ScrollGroup(ScrollDirection::VERTICAL,
      Size(0, 260), Point(0, 0)));
  }

  TEST_CASE("stack") {
    auto document = Document();
    auto report = ImportReport();
    auto& group = import_group(document, R"({"contentStackType": "horizontal",
      "isContentAware": true, "hasContentBackground": true,
      "contentPadding": {"top": 1, "right": 2, "bottom": 3, "left": 4}})",
      &report);
    REQUIRE(report.m_unconsumed.empty());
    REQUIRE(group.m_stack == Stack(Orientation::HORIZONTAL,
      std::map<NodeId, double>({{FIRST_ID, 8}}), Margins(1, 2, 3, 4), true));
    REQUIRE(!group.m_padding);
    REQUIRE(!document.get(FIRST_ID).m_header.m_stack_margin);
  }

  TEST_CASE("padding") {
    auto document = Document();
    auto& group = import_group(document, R"({"isContentAware": true,
      "hasContentBackground": true, "contentPadding": {"top": 5, "right": 6,
      "bottom": 7, "left": 8}})");
    REQUIRE(group.m_padding == Padding(Margins(5, 6, 7, 8), true, true));
    REQUIRE(!group.m_stack);
    REQUIRE(document.get(FIRST_ID).m_header.m_stack_margin == 8);
    auto aware = Document();
    auto report = ImportReport();
    REQUIRE(import_group(aware, R"({"isContentAware": true})", &report).
      m_padding == Padding(Margins(), true, false));
    REQUIRE(report.m_unconsumed.empty());
    auto background = Document();
    REQUIRE(import_group(background, R"({"isContentAware": true,
      "hasContentBackground": true})").m_padding ==
        Padding(Margins(), true, true));
  }
}
