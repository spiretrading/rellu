#include <doctest/doctest.h>
#include "Rellu/Editor/Selection.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  void edit_header(Document& document, const NodeId& id, auto edit) {
    auto transaction = Transaction(document);
    auto header = document.get(id).m_header;
    edit(header);
    transaction.replace_header(header);
    transaction.commit();
  }
}

TEST_SUITE("Selection") {
  TEST_CASE("select") {
    auto document = Document();
    auto scene = build_scene(document);
    auto selection = Selection(document);
    auto count = 0;
    auto subscription = selection.subscribe([&] { ++count; });
    REQUIRE(selection.is_empty());
    REQUIRE(selection.get_primary().is_nil());
    selection.select(scene.m_rectangle);
    REQUIRE(selection.get_nodes() == std::vector{scene.m_rectangle});
    REQUIRE(selection.get_primary() == scene.m_rectangle);
    REQUIRE(count == 1);
    selection.select(scene.m_rectangle);
    REQUIRE(count == 1);
    selection.select({scene.m_group, generate_node_id(), scene.m_loose,
      scene.m_group});
    REQUIRE(selection.get_nodes() == std::vector{scene.m_group, scene.m_loose});
    REQUIRE(selection.get_primary() == scene.m_loose);
    REQUIRE(selection.get_size() == 2);
    REQUIRE(selection.contains(scene.m_group));
    REQUIRE(!selection.contains(scene.m_rectangle));
    selection.select({scene.m_group, scene.m_loose}, scene.m_group);
    REQUIRE(selection.get_primary() == scene.m_group);
    REQUIRE(count == 3);
    selection.select(NodeId());
    REQUIRE(selection.is_empty());
    REQUIRE(selection.get_primary().is_nil());
    REQUIRE(count == 4);
    selection.clear();
    REQUIRE(count == 4);
  }

  TEST_CASE("add_remove_toggle") {
    auto document = Document();
    auto scene = build_scene(document);
    auto selection = Selection(document);
    selection.add(scene.m_rectangle);
    selection.add(scene.m_group);
    selection.add(generate_node_id());
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_rectangle, scene.m_group});
    REQUIRE(selection.get_primary() == scene.m_group);
    selection.add(scene.m_rectangle);
    REQUIRE(selection.get_primary() == scene.m_rectangle);
    REQUIRE(selection.get_size() == 2);
    selection.remove(scene.m_rectangle);
    REQUIRE(selection.get_nodes() == std::vector{scene.m_group});
    REQUIRE(selection.get_primary() == scene.m_group);
    selection.toggle(scene.m_loose);
    REQUIRE(selection.contains(scene.m_loose));
    REQUIRE(selection.get_primary() == scene.m_loose);
    selection.toggle(scene.m_loose);
    REQUIRE(!selection.contains(scene.m_loose));
    REQUIRE(selection.get_primary() == scene.m_group);
  }

  TEST_CASE("extend") {
    auto document = Document();
    auto scene = build_scene(document);
    auto selection = Selection(document);
    selection.extend(scene.m_rectangle);
    REQUIRE(selection.get_nodes() == std::vector{scene.m_rectangle});
    selection.extend(scene.m_mask);
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_rectangle, scene.m_group, scene.m_mask});
    REQUIRE(selection.get_primary() == scene.m_rectangle);
    selection.extend(scene.m_group);
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_rectangle, scene.m_group});
    selection.select(scene.m_instance);
    selection.extend(scene.m_group);
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_group, scene.m_mask, scene.m_instance});
    REQUIRE(selection.get_primary() == scene.m_instance);
    selection.extend(scene.m_ellipse);
    REQUIRE(selection.get_nodes() == std::vector{scene.m_group, scene.m_mask,
      scene.m_instance, scene.m_ellipse});
    REQUIRE(selection.get_primary() == scene.m_ellipse);
    selection.select(scene.m_artboard);
    selection.extend(scene.m_loose);
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_artboard, scene.m_loose});
  }

  TEST_CASE("extend_selection") {
    auto document = Document();
    auto payload = Payload(Group());
    auto group = Group();
    SUBCASE("component") {
      group.m_component_instance = ComponentInstance();
      payload = group;
    }
    SUBCASE("mask") {
      auto shape = MaskShape();
      shape.m_geometry = RectangleShape(Rect(0, 0, 10, 10));
      group.m_mask = Mask(std::vector{shape});
      payload = group;
    }
    SUBCASE("stack") {
      group.m_stack = Stack();
      payload = group;
    }
    SUBCASE("repeat_grid") {
      group.m_repeat_grid =
        RepeatGrid(Size(20, 10), 5, 5, 1, 1, Size(20, 10));
      payload = group;
    }
    SUBCASE("boolean_group") {
      auto shape = Shape();
      shape.m_geometry = CompoundShape(CompoundOperation::UNION,
        Shared(make_rectangle(Rect(0, 0, 10, 10))));
      payload = shape;
    }
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header("Board"), Artboard());
    auto add = [&] (const NodeId& parent) {
      return transaction.append(
        parent, make_header("Layer"), make_rectangle_shape(10, 10));
    };
    auto loose = add(board);
    auto plain = transaction.append(board, make_header("Plain"), Group());
    auto inner = add(plain);
    auto container =
      transaction.append(board, make_header("Container"), payload);
    auto content =
      transaction.append(container, make_header("Content"), Group());
    auto first = add(content);
    auto second = add(content);
    transaction.commit();
    auto extend = [&] (const std::vector<NodeId>& nodes, const NodeId& id) {
      return extend_selection(document, nodes, id);
    };
    REQUIRE(extend({}, first) == std::vector{first});
    REQUIRE(extend({first}, first) == std::vector{first});
    REQUIRE(extend({first}, second) == std::vector{first, second});
    REQUIRE(extend({loose}, inner) == std::vector{loose, inner});
    REQUIRE(extend({loose, inner}, plain) == std::vector{loose, plain});
    REQUIRE(extend({plain}, inner) == std::vector{inner});
    REQUIRE(extend({loose, inner}, board) == std::vector{board});
    REQUIRE(extend({board}, loose) == std::vector{loose});
    if(payload == Payload(Group())) {
      REQUIRE(extend({loose}, first) == std::vector{loose, first});
      return;
    }
    REQUIRE(extend({loose}, first) == std::vector{loose, container});
    REQUIRE(extend({first, second}, inner) == std::vector{container, inner});
    REQUIRE(extend({loose, container}, first) ==
      std::vector{loose, container});
  }

  TEST_CASE("extend_selection_across_containers") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_component_instance = ComponentInstance();
    auto add = [&] (const NodeId& parent, const Payload& payload) {
      return transaction.append(parent, make_header("Layer"), payload);
    };
    auto first = add(NodeId(), group);
    auto first_layer = add(first, make_rectangle_shape(10, 10));
    auto nested = add(first, group);
    auto nested_layer = add(nested, make_rectangle_shape(10, 10));
    auto second = add(NodeId(), group);
    auto second_layer = add(second, make_rectangle_shape(10, 10));
    transaction.commit();
    REQUIRE(extend_selection(document, {nested_layer}, first_layer) ==
      std::vector{nested, first_layer});
    REQUIRE(extend_selection(document, {first_layer}, nested_layer) ==
      std::vector{first_layer, nested});
    REQUIRE(extend_selection(document, {nested_layer}, second_layer) ==
      std::vector{first, second});
  }

  TEST_CASE("combine_selection") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto add = [&] (const NodeId& parent, const Payload& payload) {
      return transaction.append(parent, make_header("Layer"), payload);
    };
    auto instance = Group();
    instance.m_component_instance = ComponentInstance();
    auto first = add(NodeId(), make_rectangle_shape(10, 10));
    auto group = add(NodeId(), Group());
    auto inner = add(group, make_rectangle_shape(10, 10));
    auto outer = add(NodeId(), instance);
    auto layer = add(outer, make_rectangle_shape(10, 10));
    auto sibling = add(outer, make_rectangle_shape(10, 10));
    auto last = add(NodeId(), make_rectangle_shape(10, 10));
    transaction.commit();
    auto combine = [&] (const std::vector<NodeId>& nodes, bool is_range) {
      return combine_selection(document, nodes, is_range);
    };
    REQUIRE(combine({}, false).empty());
    REQUIRE(combine({first}, true) == std::vector{first});
    auto range = std::vector{first, last, group, inner, layer, outer, sibling};
    REQUIRE(combine(range, true) == std::vector{first, last, group, outer});
    REQUIRE(combine(range, false) == std::vector{first, last, inner, outer});
    REQUIRE(combine({layer, sibling, first}, true) ==
      std::vector{layer, sibling});
    REQUIRE(combine({layer, sibling, first}, false) ==
      std::vector{outer, first});
    REQUIRE(combine({group, inner, first}, true) == std::vector{inner, first});
    auto nodes = std::vector<NodeId>();
    for(auto& id : range) {
      nodes = extend_selection(document, nodes, id);
    }
    REQUIRE(combine(range, false) == nodes);
  }

  TEST_CASE("select_all") {
    auto document = Document();
    auto scene = build_scene(document);
    auto selection = Selection(document);
    selection.select_all(scene.m_artboard);
    REQUIRE(selection.get_nodes() == std::vector{scene.m_rectangle,
      scene.m_group, scene.m_mask, scene.m_instance});
    REQUIRE(selection.get_primary() == scene.m_instance);
    edit_header(document, scene.m_mask, [] (auto& header) {
      header.m_is_locked = true;
    });
    edit_header(document, scene.m_group, [] (auto& header) {
      header.m_is_visible = false;
    });
    selection.select_all(scene.m_artboard);
    REQUIRE(selection.get_nodes() == std::vector{scene.m_rectangle,
      scene.m_group, scene.m_mask, scene.m_instance});
    selection.select_all(NodeId());
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_artboard, scene.m_loose});
  }

  TEST_CASE("removal") {
    auto document = Document();
    auto scene = build_scene(document);
    auto selection = Selection(document);
    auto count = 0;
    auto subscription = selection.subscribe([&] { ++count; });
    selection.select({scene.m_rectangle, scene.m_ellipse, scene.m_loose},
      scene.m_ellipse);
    {
      auto transaction = Transaction(document);
      transaction.remove(scene.m_group);
      transaction.commit();
    }
    REQUIRE(count == 2);
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_rectangle, scene.m_loose});
    REQUIRE(selection.get_primary() == scene.m_loose);
    REQUIRE(document.undo());
    REQUIRE(count == 2);
    REQUIRE(selection.get_nodes() ==
      std::vector{scene.m_rectangle, scene.m_loose});
    {
      auto transaction = Transaction(document);
      transaction.remove(scene.m_artboard);
      transaction.remove(scene.m_loose);
      transaction.commit();
    }
    REQUIRE(selection.is_empty());
    REQUIRE(selection.get_primary().is_nil());
    REQUIRE(count == 3);
  }
}
