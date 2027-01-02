#include <doctest/doctest.h>
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/History.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  struct Box {
    NodeId m_group;
    NodeId m_a;
    NodeId m_b;
    NodeId m_c;
  };

  Box build_box(Document& document) {
    auto box = Box();
    auto transaction = Transaction(document);
    box.m_group = transaction.append(
      NodeId(), make_header("Box", make_translation(100, 100)), Group());
    box.m_a = transaction.append(box.m_group, make_header("A"),
      make_rectangle_shape(100, 20));
    box.m_b = transaction.append(box.m_group,
      make_header("B", make_translation(0, 100)),
      make_rectangle_shape(100, 30));
    box.m_c = transaction.append(box.m_group,
      make_header("C", make_translation(0, 50)),
      make_rectangle_shape(100, 40));
    transaction.commit();
    document.clear_history();
    return box;
  }

  Rect get_frame(const Document& document, const NodeId& id) {
    return *get_bounds(document, id, get_transform(document, id));
  }

  void require_frame(
      const Document& document, const NodeId& id, const Rect& expected) {
    auto frame = get_frame(document, id);
    REQUIRE(frame.m_x == doctest::Approx(expected.m_x));
    REQUIRE(frame.m_y == doctest::Approx(expected.m_y));
    REQUIRE(frame.m_width == doctest::Approx(expected.m_width));
    REQUIRE(frame.m_height == doctest::Approx(expected.m_height));
  }

  const Group& get_group(const Document& document, const NodeId& id) {
    return *document.get(id).get_group();
  }
}

TEST_SUITE("StackCommands") {
  TEST_CASE("enable") {
    auto document = Document();
    auto box = build_box(document);
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box.m_group}, Orientation::VERTICAL, estimate_text_bounds));
    REQUIRE(history.get_undo_label() == "Stack");
    auto& stack = *get_group(document, box.m_group).m_stack;
    REQUIRE(stack.m_orientation == Orientation::VERTICAL);
    REQUIRE(document.get(box.m_group).m_children ==
      std::vector{box.m_b, box.m_c, box.m_a});
    REQUIRE(stack.m_spacing.at(box.m_a) == 30);
    REQUIRE(stack.m_spacing.at(box.m_c) == 10);
    REQUIRE(!stack.m_spacing.contains(box.m_b));
    require_frame(document, box.m_a, Rect(0, 0, 100, 20));
    require_frame(document, box.m_c, Rect(0, 50, 100, 40));
    require_frame(document, box.m_b, Rect(0, 100, 100, 30));
    history.undo();
    REQUIRE(!get_group(document, box.m_group).m_stack);
    REQUIRE(document.get(box.m_group).m_children ==
      std::vector{box.m_a, box.m_b, box.m_c});
  }

  TEST_CASE("enable_without_children") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = transaction.append(NodeId(), make_header("Box"), Group());
    transaction.commit();
    document.clear_history();
    auto original = document.get(group);
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(std::vector{group},
      get_natural_orientation(document, group, estimate_text_bounds),
      estimate_text_bounds));
    auto& stack = *get_group(document, group).m_stack;
    REQUIRE(!stack.m_has_background);
    REQUIRE(stack.m_spacing.empty());
    REQUIRE(history.undo());
    REQUIRE(document.get(group) == original);
  }

  TEST_CASE("overlapping_children") {
    auto document = Document();
    auto group = NodeId();
    auto items = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      group = transaction.append(
        NodeId(), make_header("Box", make_translation(100, 100)), Group());
      for(auto& [x, width, is_visible] : std::vector{
          std::tuple(80, 20, true), std::tuple(30, 30, true),
          std::tuple(85, 10, false), std::tuple(0, 40, true),
          std::tuple(65, 5, false)}) {
        auto header = make_header("Item", make_translation(x, 0));
        header.m_is_visible = is_visible;
        items.push_back(
          transaction.append(group, header, make_rectangle_shape(width, 20)));
      }
      transaction.commit();
      document.clear_history();
    }
    auto places = std::vector<Rect>();
    for(auto& item : items) {
      places.push_back(*get_world_bounds(document, item));
    }
    auto original = document.get(group);
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{group}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto& stack = *get_group(document, group).m_stack;
    auto& children = document.get(group).m_children;
    REQUIRE(children.size() == 3);
    REQUIRE(document.get(children[0]).m_children ==
      std::vector{items[0], items[2]});
    REQUIRE(children[1] == items[4]);
    REQUIRE(document.get(children[2]).m_children ==
      std::vector{items[1], items[3]});
    REQUIRE(!stack.m_has_background);
    REQUIRE(stack.m_spacing ==
      std::map<NodeId, double>({{children[1], 0}, {children[2], 20}}));
    for(auto i = std::size_t(0); i != items.size(); ++i) {
      REQUIRE(*get_world_bounds(document, items[i]) == places[i]);
    }
    REQUIRE(history.undo());
    REQUIRE(document.get(group) == original);
    REQUIRE(document.get(items[1]).m_parent == group);
  }

  TEST_CASE("covering_child") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = transaction.append(NodeId(), make_header("Box"), Group());
    auto background = transaction.append(
      group, make_header("Background"), make_rectangle_shape(100, 40));
    auto right = transaction.append(group,
      make_header("Right", make_translation(60, 10)),
      make_rectangle_shape(35, 20));
    auto left = transaction.append(group,
      make_header("Left", make_translation(10, 10)),
      make_rectangle_shape(40, 25));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    REQUIRE(get_natural_orientation(
      document, group, estimate_text_bounds) == Orientation::HORIZONTAL);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{group}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto& stack = *get_group(document, group).m_stack;
    REQUIRE(document.get(group).m_children ==
      std::vector{background, right, left});
    REQUIRE(stack.m_has_background);
    REQUIRE(stack.m_padding == Margins(10, 5, 5, 10));
    REQUIRE(stack.m_spacing == std::map<NodeId, double>({{left, 10}}));
    require_frame(document, background, Rect(0, 0, 100, 40));
    require_frame(document, right, Rect(60, 10, 35, 20));
  }

  TEST_CASE("background_smaller_than_content") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = transaction.append(NodeId(), make_header("Box"), Group());
    auto arrow = transaction.append(group,
      make_header("Arrow", make_translation(9, 5)),
      make_rectangle_shape(6, 6));
    auto area = transaction.append(
      group, make_header("Area"), make_rectangle_shape(25, 16));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{group}, Orientation::VERTICAL, estimate_text_bounds));
    auto& stack = *get_group(document, group).m_stack;
    REQUIRE(stack.m_has_background);
    REQUIRE(stack.m_padding == Margins(-5, -10, -5, -9));
    require_frame(document, arrow, Rect(9, 5, 6, 6));
    require_frame(document, area, Rect(0, 0, 25, 16));
  }

  TEST_CASE("padding_of_several_backgrounds") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = transaction.append(NodeId(), make_header("Box"), Group());
    transaction.append(
      group, make_header("Area"), make_rectangle_shape(94, 36));
    auto band = transaction.append(group,
      make_header("Band", make_translation(10, 11)),
      make_rectangle_shape(73, 13));
    auto left = transaction.append(group,
      make_header("Left", make_translation(31, 22)),
      make_rectangle_shape(3, 3));
    auto right = transaction.append(group,
      make_header("Right", make_translation(80, 10)),
      make_rectangle_shape(3, 3));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{group}, true, estimate_text_bounds));
    REQUIRE(get_padding(document, group) == Margins(10, 11, 11, 10));
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{group}, Orientation::HORIZONTAL, estimate_text_bounds));
    auto& stack = *get_group(document, group).m_stack;
    REQUIRE(stack.m_has_background);
    REQUIRE(stack.m_padding == Margins(10, 11, 11, 31));
    require_frame(document, document.get(group).m_children.front(),
      Rect(0, 0, 94, 36));
    require_frame(document, band, Rect(10, 11, 73, 13));
    require_frame(document, left, Rect(31, 22, 3, 3));
    require_frame(document, right, Rect(80, 10, 3, 3));
    history.undo();
    REQUIRE(get_padding(document, group) == Margins(10, 11, 11, 10));
    require_frame(document, band, Rect(10, 11, 73, 13));
  }

  TEST_CASE("direction_of_overlapping_children") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = transaction.append(NodeId(), make_header("Box"), Group());
    transaction.append(
      group, make_header("First"), make_rectangle_shape(100, 20));
    transaction.append(group, make_header("Second", make_translation(60, 30)),
      make_rectangle_shape(100, 20));
    transaction.commit();
    REQUIRE(get_natural_orientation(
      document, group, estimate_text_bounds) == Orientation::VERTICAL);
  }

  TEST_CASE("arrange_labels") {
    auto document = Document();
    auto box = build_box(document);
    auto history = History(document);
    auto registry = CommandRegistry();
    add_standard_commands(registry);
    auto get_label = [&] (const char* name) {
      return registry.make(name, document, std::vector{box.m_b})->get_label();
    };
    REQUIRE(get_label("arrange.bring_forward") == "Bring Forward");
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box.m_group}, Orientation::VERTICAL, estimate_text_bounds));
    REQUIRE(get_label("arrange.bring_to_front") == "Move First");
    REQUIRE(get_label("arrange.bring_forward") == "Move Up");
    REQUIRE(get_label("arrange.send_backward") == "Move Down");
    REQUIRE(get_label("arrange.send_to_back") == "Move Last");
    history.execute(std::make_unique<SetStackCommand>(std::vector{box.m_group},
      Orientation::HORIZONTAL, estimate_text_bounds));
    REQUIRE(get_label("arrange.bring_forward") == "Move Left");
    REQUIRE(get_label("arrange.send_backward") == "Move Right");
  }

  TEST_CASE("direction") {
    auto document = Document();
    auto box = build_box(document);
    auto history = History(document);
    REQUIRE(get_natural_orientation(document, box.m_group,
      estimate_text_bounds) == Orientation::VERTICAL);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box.m_group}, Orientation::VERTICAL, estimate_text_bounds));
    history.execute(std::make_unique<SetStackCommand>(std::vector{box.m_group},
      Orientation::HORIZONTAL, estimate_text_bounds));
    require_frame(document, box.m_a, Rect(0, 0, 100, 20));
    require_frame(document, box.m_c, Rect(130, 50, 100, 40));
    require_frame(document, box.m_b, Rect(240, 100, 100, 30));
    REQUIRE(get_natural_orientation(document, box.m_group,
      estimate_text_bounds) == Orientation::HORIZONTAL);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box.m_group}, std::nullopt, estimate_text_bounds));
    REQUIRE(!get_group(document, box.m_group).m_stack);
  }

  TEST_CASE("spacing") {
    auto document = Document();
    auto box = build_box(document);
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box.m_group}, Orientation::VERTICAL, estimate_text_bounds));
    history.execute(std::make_unique<SetStackSpacingCommand>(
      std::vector{box.m_group}, 5, estimate_text_bounds));
    REQUIRE(history.get_undo_label() == "Spacing");
    require_frame(document, box.m_c, Rect(0, 25, 100, 40));
    require_frame(document, box.m_b, Rect(0, 70, 100, 30));
    history.merge(std::make_unique<SetStackSpacingCommand>(
      std::vector{box.m_group}, 8, estimate_text_bounds));
    require_frame(document, box.m_b, Rect(0, 76, 100, 30));
    REQUIRE(history.get_undo_count() == 2);
    history.execute(std::make_unique<SetStackSpacingCommand>(
      box.m_group, box.m_a, 0, estimate_text_bounds));
    require_frame(document, box.m_c, Rect(0, 20, 100, 40));
    require_frame(document, box.m_b, Rect(0, 68, 100, 30));
    auto& stack = *get_group(document, box.m_group).m_stack;
    REQUIRE(stack.m_spacing.at(box.m_a) == 0);
    REQUIRE(stack.m_spacing.at(box.m_c) == 8);
    history.execute(
      std::make_unique<SetVisibilityCommand>(std::vector{box.m_c}, false));
    history.execute(std::make_unique<SetStackSpacingCommand>(
      std::vector{box.m_group}, 12, estimate_text_bounds));
    auto& hidden = *get_group(document, box.m_group).m_stack;
    REQUIRE(hidden.m_spacing.at(box.m_a) == 12);
    REQUIRE(hidden.m_spacing.at(box.m_c) == 8);
  }

  TEST_CASE("opposite_negative_padding") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = transaction.append(NodeId(), make_header("Box"), Group());
    auto background = transaction.append(
      group, make_header("Background"), make_rectangle_shape(100, 60));
    transaction.append(group, make_header("Content"),
      make_rectangle_shape(100, 60));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{group}, true, estimate_text_bounds));
    history.execute(std::make_unique<SetPaddingValueCommand>(
      std::vector{group}, PaddingSide::LEFT, -9, estimate_text_bounds));
    history.execute(std::make_unique<SetPaddingValueCommand>(
      std::vector{group}, PaddingSide::RIGHT, -91, estimate_text_bounds));
    history.execute(std::make_unique<SetPaddingValueCommand>(
      std::vector{group}, PaddingSide::RIGHT, 12, estimate_text_bounds));
    REQUIRE(get_padding(document, group)->m_left == -9);
    REQUIRE(get_padding(document, group)->m_right == 12);
    require_frame(document, background, Rect(9, 0, 103, 60));
  }

  TEST_CASE("padding") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = transaction.append(NodeId(), make_header("Box"), Group());
    auto background = transaction.append(
      group, make_header("Background"), make_rectangle_shape(300, 300));
    auto content = transaction.append(group,
      make_header("Content", make_translation(40, 50)),
      make_rectangle_shape(100, 60));
    transaction.append(group,
      make_header("Outside", make_translation(-5, 10)),
      make_rectangle_shape(10, 10));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    REQUIRE(!get_padding(document, group));
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{group}, true, estimate_text_bounds));
    REQUIRE(history.get_undo_label() == "Padding");
    REQUIRE(get_padding(document, group) == Margins(10, 160, 190, -5));
    require_frame(document, background, Rect(0, 0, 300, 300));
    history.execute(std::make_unique<SetPaddingValueCommand>(
      std::vector{group}, PaddingSide::ALL, 10, estimate_text_bounds));
    REQUIRE(get_padding(document, group) == Margins(10, 10, 10, 10));
    require_frame(document, background, Rect(-15, 0, 165, 120));
    history.merge(std::make_unique<SetPaddingValueCommand>(
      std::vector{group}, PaddingSide::ALL, 12, estimate_text_bounds));
    REQUIRE(history.get_undo_count() == 2);
    history.execute(std::make_unique<SetPaddingValueCommand>(
      std::vector{group}, PaddingSide::LEFT, -5, estimate_text_bounds));
    REQUIRE(get_padding(document, group) == Margins(12, 12, 12, -5));
    require_frame(document, background, Rect(0, -2, 152, 124));
    history.execute(std::make_unique<SetPaddingValueCommand>(
      std::vector{group}, PaddingSide::LEFT, -20, estimate_text_bounds));
    REQUIRE(get_padding(document, group) == Margins(12, 12, 12, -9));
    REQUIRE(limit_padding(document, group, Margins(12, -200, 12, -200),
      true, false, estimate_text_bounds) == Margins(12, -9, 12, -9));
    REQUIRE(limit_padding(document, group, Margins(12, -200, 12, -9), false,
      false, estimate_text_bounds) == Margins(12, -99, 12, -9));
    REQUIRE(limit_padding(document, group, Margins(-200, -200, -200, -200),
      false, true, estimate_text_bounds) == Margins(-9, -9, -9, -9));
    require_frame(document, content, Rect(40, 50, 100, 60));
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{group}, false, estimate_text_bounds));
    REQUIRE(!get_padding(document, group));
    REQUIRE(!get_group(document, group).m_padding);
  }

  TEST_CASE("padding_of_background_smaller_than_content") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = transaction.append(NodeId(), make_header("Box"), Group());
    auto arrow = transaction.append(group,
      make_header("Arrow", make_translation(9, 5)),
      make_rectangle_shape(6, 6));
    auto area = transaction.append(
      group, make_header("Area"), make_rectangle_shape(25, 16));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{group}, true, estimate_text_bounds));
    auto& padding = *get_group(document, group).m_padding;
    REQUIRE(padding.m_has_background);
    REQUIRE(padding.m_padding == Margins(-5, -10, -5, -9));
    require_frame(document, arrow, Rect(9, 5, 6, 6));
    require_frame(document, area, Rect(0, 0, 25, 16));
  }

  TEST_CASE("content_aware_padding") {
    auto document = Document();
    auto box = build_box(document);
    {
      auto transaction = Transaction(document);
      auto group = get_group(document, box.m_group);
      group.m_padding = Padding(Margins(), true, false);
      transaction.replace_payload(box.m_group, group);
      transaction.commit();
    }
    auto history = History(document);
    REQUIRE(get_padding(document, box.m_group) == Margins());
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box.m_group}, false, estimate_text_bounds));
    REQUIRE(!get_group(document, box.m_group).m_padding);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{box.m_group}, true, estimate_text_bounds));
    REQUIRE(get_group(document, box.m_group).m_padding ==
      Padding(Margins(), true, false));
    require_frame(document, box.m_b, Rect(0, 100, 100, 30));
  }

  TEST_CASE("stack_padding") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_padding = Padding(Margins(5, 5, 5, 5), true, true);
    auto id = transaction.append(NodeId(), make_header("Box"), group);
    transaction.append(id, make_header("Background"),
      make_rectangle_shape(110, 80));
    auto first = transaction.append(id,
      make_header("First", make_translation(5, 45)),
      make_rectangle_shape(100, 30));
    auto second = transaction.append(id,
      make_header("Second", make_translation(5, 5)),
      make_rectangle_shape(100, 30));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{id}, Orientation::VERTICAL, estimate_text_bounds));
    auto& payload = get_group(document, id);
    REQUIRE(!payload.m_padding);
    REQUIRE(payload.m_stack->m_has_background);
    REQUIRE(payload.m_stack->m_padding == Margins(5, 5, 5, 5));
    REQUIRE(payload.m_stack->m_spacing.at(second) == 10);
    require_frame(document, first, Rect(5, 45, 100, 30));
    REQUIRE(get_padding(document, id) == Margins(5, 5, 5, 5));
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{id}, std::nullopt, estimate_text_bounds));
    REQUIRE(get_group(document, id).m_padding ==
      Padding(Margins(5, 5, 5, 5), true, true));
  }

  TEST_CASE("item_of_hidden_subgroup") {
    auto document = Document();
    auto box = NodeId();
    auto last = NodeId();
    auto subgroup = NodeId();
    auto layer = NodeId();
    {
      auto transaction = Transaction(document);
      box = transaction.append(
        NodeId(), make_header("Box", make_translation(100, 100)), Group());
      last = transaction.append(box,
        make_header("Last", make_translation(0, 60)),
        make_rectangle_shape(100, 20));
      auto group = transaction.append(
        box, make_header("Group", make_translation(0, 30)), Group());
      subgroup = transaction.append(group, make_header("Subgroup"), Group());
      layer = transaction.append(
        subgroup, make_header("Layer"), make_rectangle_shape(100, 20));
      transaction.append(
        box, make_header("First"), make_rectangle_shape(100, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box}, Orientation::VERTICAL, estimate_text_bounds));
    auto set_visible = [&] (const NodeId& id, bool is_visible) {
      history.execute(std::make_unique<SetVisibilityCommand>(
        std::vector{id}, is_visible));
    };
    set_visible(layer, false);
    require_frame(document, last, Rect(0, 40, 100, 20));
    history.execute(std::make_unique<SetStackSpacingCommand>(
      std::vector{box}, 15, estimate_text_bounds));
    require_frame(document, last, Rect(0, 50, 100, 20));
    set_visible(layer, true);
    require_frame(document, last, Rect(0, 70, 100, 20));
    for(auto place : {50, 40, 60}) {
      REQUIRE(history.undo());
      require_frame(document, last, Rect(0, place, 100, 20));
    }
    set_visible(subgroup, false);
    require_frame(document, last, Rect(0, 30, 100, 20));
  }

  TEST_CASE("overlap_of_freed_items") {
    auto document = Document();
    auto box = NodeId();
    auto last = NodeId();
    auto lower = NodeId();
    auto upper = NodeId();
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      box = transaction.append(
        NodeId(), make_header("Box", make_translation(100, 100)), Group());
      last = transaction.append(box,
        make_header("Last", make_translation(0, 30)),
        make_rectangle_shape(100, 20));
      group = transaction.append(box, make_header("Group"), Group());
      lower = transaction.append(
        group, make_header("Lower"), make_rectangle_shape(100, 20));
      upper = transaction.append(group,
        make_header("Upper", make_translation(0, -15)),
        make_rectangle_shape(100, 20));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box}, Orientation::VERTICAL, estimate_text_bounds));
    history.execute(std::make_unique<UngroupCommand>(std::vector{group}));
    auto& spacing = get_group(document, box).m_stack->m_spacing;
    REQUIRE(spacing.at(upper) == -5);
    REQUIRE(spacing.at(lower) == 10);
    require_frame(document, upper, Rect(0, -15, 100, 20));
    require_frame(document, lower, Rect(0, 5, 100, 20));
    require_frame(document, last, Rect(0, 35, 100, 20));
    REQUIRE(history.undo());
    require_frame(document, last, Rect(0, 30, 100, 20));
  }

  TEST_CASE("kept_margins") {
    auto document = Document();
    auto box = build_box(document);
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box.m_group}, Orientation::VERTICAL, estimate_text_bounds));
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box.m_group}, std::nullopt, estimate_text_bounds));
    REQUIRE(document.get(box.m_a).m_header.m_stack_margin == 30);
    REQUIRE(document.get(box.m_c).m_header.m_stack_margin == 10);
    REQUIRE(!document.get(box.m_b).m_header.m_stack_margin);
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{box.m_c}, Arrangement::SEND_TO_BACK));
    REQUIRE(!document.get(box.m_c).m_header.m_stack_margin);
    REQUIRE(document.get(box.m_a).m_header.m_stack_margin == 30);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box.m_group}, Orientation::VERTICAL, estimate_text_bounds));
    REQUIRE(!document.get(box.m_a).m_header.m_stack_margin);
    REQUIRE(get_group(document, box.m_group).m_stack->m_spacing.contains(
      box.m_a));
  }

  TEST_CASE("background") {
    auto document = Document();
    auto box = build_box(document);
    auto history = History(document);
    auto registry = CommandRegistry();
    add_standard_commands(registry);
    auto make = [&] (const char* name, const NodeId& item) {
      return registry.make(name, document, std::vector{item});
    };
    REQUIRE(!make("object.stack.make_background", box.m_c));
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box.m_group}, Orientation::VERTICAL, estimate_text_bounds));
    REQUIRE(!make("object.stack.replace_background", box.m_c));
    REQUIRE(!registry.make("object.stack.make_background", document,
      std::vector{box.m_a, box.m_c}));
    auto command = make("object.stack.make_background", box.m_c);
    REQUIRE(command);
    REQUIRE(command->get_label() == "Make Background");
    auto recorded = require_undoable(history, std::move(command));
    REQUIRE(recorded->get_selection() == std::vector{box.m_c});
    REQUIRE(document.get(box.m_group).m_children ==
      std::vector{box.m_c, box.m_b, box.m_a});
    auto& stack = *get_group(document, box.m_group).m_stack;
    REQUIRE(stack.m_has_background);
    REQUIRE(!stack.m_spacing.contains(box.m_c));
    REQUIRE(stack.m_spacing.at(box.m_a) == 30);
    require_frame(document, box.m_a, Rect(0, 0, 100, 20));
    require_frame(document, box.m_b, Rect(0, 50, 100, 30));
    require_frame(document, box.m_c, Rect(0, 0, 100, 80));
    REQUIRE(!make("object.stack.make_background", box.m_b));
    REQUIRE(!make("object.stack.replace_background", box.m_c));
    command = make("object.stack.replace_background", box.m_b);
    REQUIRE(command);
    REQUIRE(command->get_label() == "Replace Background");
    require_undoable(history, std::move(command));
    REQUIRE(!document.find(box.m_c));
    REQUIRE(document.get(box.m_group).m_children ==
      std::vector{box.m_b, box.m_a});
    REQUIRE(get_group(document, box.m_group).m_stack->m_spacing.empty());
    require_frame(document, box.m_b, Rect(0, 0, 100, 20));
    REQUIRE(!make("object.stack.replace_background", box.m_a));
  }

  TEST_CASE("move_items") {
    auto document = Document();
    auto box = build_box(document);
    auto history = History(document);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{box.m_group}, Orientation::VERTICAL, estimate_text_bounds));
    REQUIRE(get_stack_items(document, box.m_group) ==
      std::vector{box.m_a, box.m_c, box.m_b});
    REQUIRE(!make_stack_nudge(document, std::vector{box.m_c}, Point(1, 0)));
    REQUIRE(!make_stack_nudge(document, std::vector{box.m_group},
      Point(0, 1)));
    auto down = make_stack_nudge(document, std::vector{box.m_c}, Point(0, 1));
    REQUIRE(down);
    REQUIRE(down->get_label() == "Reorder");
    history.execute(std::move(down));
    REQUIRE(get_stack_items(document, box.m_group) ==
      std::vector{box.m_a, box.m_b, box.m_c});
    require_frame(document, box.m_b, Rect(0, get_frame(document, box.m_a).
      get_bottom() + get_stack_margin(document,
        *get_group(document, box.m_group).m_stack, box.m_a), 100, 30));
    history.execute(make_stack_nudge(
      document, std::vector{box.m_a, box.m_b}, Point(0, 1)));
    REQUIRE(get_stack_items(document, box.m_group) ==
      std::vector{box.m_c, box.m_a, box.m_b});
    history.execute(make_stack_nudge(
      document, std::vector{box.m_b}, Point(0, -1)));
    REQUIRE(get_stack_items(document, box.m_group) ==
      std::vector{box.m_c, box.m_b, box.m_a});
  }
}
