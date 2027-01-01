#include <stdexcept>
#include <doctest/doctest.h>
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/History.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  struct Board {
    NodeId m_artboard;
    NodeId m_rectangle;
    NodeId m_text;
    NodeId m_group;
    NodeId m_face;
  };

  Board build_board(Document& document) {
    auto board = Board();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(100, 50, 400, 300);
    board.m_artboard =
      transaction.append(NodeId(), make_header("Artboard"), artboard);
    board.m_rectangle = transaction.append(board.m_artboard,
      make_header("Rectangle", make_translation(10, 10)),
      make_rectangle_shape(40, 20));
    auto text = make_text(u"Label");
    text.m_frame = AreaFrame(Size(40, 20));
    board.m_text = transaction.append(board.m_artboard,
      make_header("Text", make_translation(10, 30)), text);
    board.m_group = transaction.append(board.m_artboard,
      make_header("Card", make_translation(200, 100)), Group());
    board.m_face = transaction.append(board.m_group, make_header("Face"),
      make_rectangle_shape(30, 30));
    transaction.commit();
    document.clear_history();
    return board;
  }

  const ScrollGroup& get_scroll(const Document& document, const NodeId& id) {
    return *document.get(id).get_group()->m_scroll_group;
  }

  NodeId make_scroll(History& history, std::vector<NodeId> nodes,
      ScrollDirection direction) {
    auto command = history.execute(
      std::make_unique<ScrollGroupCommand>(std::move(nodes), direction));
    REQUIRE(command);
    return static_cast<const ScrollGroupCommand&>(*command).get_group();
  }

  NodeId add_rectangle(Document& document, const NodeId& parent,
      const Rect& rect) {
    auto transaction = Transaction(document);
    auto id = transaction.append(parent,
      make_header("Box", make_translation(rect.m_x, rect.m_y)),
      make_rectangle_shape(rect.m_width, rect.m_height));
    transaction.commit();
    document.clear_history();
    return id;
  }
}

TEST_SUITE("ScrollGroupCommands") {
  TEST_CASE("make") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto scroll = make_scroll(
      history, std::vector{board.m_group}, ScrollDirection::VERTICAL);
    REQUIRE(history.get_undo_label() == "Vertical Scroll");
    auto& node = document.get(scroll);
    REQUIRE(node.m_header.m_name == "Scroll Group 1");
    REQUIRE(node.m_parent == board.m_artboard);
    REQUIRE(node.m_children == std::vector{board.m_group});
    REQUIRE(is_scroll_group(document, scroll));
    REQUIRE(get_transform(document, scroll) == make_translation(200, 100));
    REQUIRE(get_transform(document, board.m_group) == Matrix());
    REQUIRE(get_scroll(document, scroll) ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 26), Point(0, 2)));
    REQUIRE(get_local_bounds(document, scroll) == Rect(0, 2, 30, 26));
    auto& constraints = node.m_header.m_constraints;
    REQUIRE(constraints.m_width);
    REQUIRE(constraints.m_height);
    REQUIRE(!constraints.m_left);
    REQUIRE(!constraints.m_top);
    history.undo();
    REQUIRE(!document.find(scroll));
    REQUIRE(document.get(board.m_group).m_parent == board.m_artboard);
    auto panning = make_scroll(history,
      std::vector{board.m_text, board.m_rectangle}, ScrollDirection::PANNING);
    REQUIRE(history.get_undo_label() == "Horizontal & Vertical Scroll");
    REQUIRE(get_transform(document, panning) == make_translation(10, 10));
    REQUIRE(document.get(panning).m_children ==
      std::vector{board.m_rectangle, board.m_text});
    REQUIRE(get_scroll(document, panning) ==
      ScrollGroup(ScrollDirection::PANNING, Size(36, 36), Point(2, 2)));
    REQUIRE(get_world_bounds(document, board.m_rectangle) ==
      Rect(110, 60, 40, 20));
  }

  TEST_CASE("visual_content") {
    auto document = Document();
    auto cell = NodeId();
    {
      auto transaction = Transaction(document);
      cell = transaction.append(NodeId(),
        make_header("Input Cell", make_translation(0, 317)), Group());
      auto container = make_rectangle_shape(110, 26);
      container.m_style.m_stroke = Stroke(make_color(200, 200, 200), 1);
      container.m_style.m_stroke->m_alignment = StrokeAlignment::OUTSIDE;
      transaction.append(cell, make_header("Container"), container);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto scroll =
      make_scroll(history, std::vector{cell}, ScrollDirection::VERTICAL);
    REQUIRE(get_transform(document, scroll) == make_translation(-1, 316));
    REQUIRE(get_transform(document, cell) == make_translation(1, 1));
    REQUIRE(get_scroll(document, scroll) ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 26), Point(0, 1)));
    REQUIRE(get_world_bounds(document, scroll) == Rect(0, 317, 110, 26));
  }

  TEST_CASE("artboard_crop") {
    auto document = Document();
    auto board = build_board(document);
    auto tall =
      add_rectangle(document, board.m_artboard, Rect(10, 250, 40, 100));
    auto wide =
      add_rectangle(document, board.m_artboard, Rect(380, 10, 50, 20));
    auto history = History(document);
    auto vertical =
      make_scroll(history, std::vector{tall}, ScrollDirection::VERTICAL);
    REQUIRE(get_scroll(document, vertical) ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 50), Point(0, 0)));
    auto horizontal =
      make_scroll(history, std::vector{wide}, ScrollDirection::HORIZONTAL);
    REQUIRE(get_scroll(document, horizontal) ==
      ScrollGroup(ScrollDirection::HORIZONTAL, Size(20, 0), Point(0, 0)));
  }

  TEST_CASE("overlapping_nodes") {
    auto document = Document();
    auto board = build_board(document);
    auto list =
      add_rectangle(document, board.m_artboard, Rect(10, 100, 100, 150));
    add_rectangle(document, board.m_artboard, Rect(10, 80, 100, 40));
    auto history = History(document);
    auto scroll =
      make_scroll(history, std::vector{list}, ScrollDirection::VERTICAL);
    REQUIRE(get_scroll(document, scroll) ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 130), Point(0, 20)));
    auto other = Document();
    auto other_board = build_board(other);
    add_rectangle(other, other_board.m_artboard, Rect(10, 80, 100, 40));
    auto under =
      add_rectangle(other, other_board.m_artboard, Rect(10, 100, 100, 150));
    auto other_history = History(other);
    auto covered = make_scroll(
      other_history, std::vector{under}, ScrollDirection::VERTICAL);
    REQUIRE(get_scroll(other, covered) ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 134), Point(0, 8)));
  }

  TEST_CASE("overlapping_group") {
    auto document = Document();
    auto board = build_board(document);
    auto list =
      add_rectangle(document, board.m_artboard, Rect(10, 200, 200, 40));
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(board.m_artboard,
        make_header("Parts", make_translation(70, 200)), Group());
      transaction.commit();
    }
    add_rectangle(document, group, Rect(0, 0, 30, 40));
    add_rectangle(document, group, Rect(90, 0, 20, 40));
    auto history = History(document);
    auto scroll =
      make_scroll(history, std::vector{list}, ScrollDirection::HORIZONTAL);
    REQUIRE(get_scroll(document, scroll) ==
      ScrollGroup(ScrollDirection::HORIZONTAL, Size(150, 0), Point(0, 0)));
    history.undo();
    {
      auto transaction = Transaction(document);
      auto header = document.get(group).m_header;
      header.m_is_visible = false;
      transaction.replace_header(std::move(header));
      transaction.commit();
    }
    scroll =
      make_scroll(history, std::vector{list}, ScrollDirection::HORIZONTAL);
    REQUIRE(get_scroll(document, scroll) ==
      ScrollGroup(ScrollDirection::HORIZONTAL, Size(180, 0), Point(10, 0)));
  }

  TEST_CASE("overlapping_component_parts") {
    auto document = Document();
    auto board = build_board(document);
    auto group = NodeId();
    {
      auto transaction = Transaction(document);
      group = transaction.append(board.m_group, make_header("Row"), Group());
      transaction.commit();
    }
    add_rectangle(document, group, Rect(0, 0, 200, 40));
    add_rectangle(document, group, Rect(150, 0, 30, 40));
    add_rectangle(document, board.m_group, Rect(0, 0, 20, 40));
    auto history = History(document);
    auto& component = static_cast<const MakeComponentCommand&>(
      *history.execute(std::make_unique<MakeComponentCommand>(
        std::vector{board.m_group})));
    auto main = component.get_main();
    auto& duplicate = static_cast<const DuplicateCommand&>(
      *history.execute(
        std::make_unique<DuplicateCommand>(std::vector{main})));
    auto copy = duplicate.get_copies().front();
    auto find_list = [&] (const NodeId& instance) {
      return document.get(
        document.get(instance).m_children[1]).m_children.front();
    };
    for(auto& instance : {copy, main}) {
      auto scroll = make_scroll(history, std::vector{find_list(instance)},
        ScrollDirection::HORIZONTAL);
      REQUIRE(get_scroll(document, scroll) ==
        ScrollGroup(ScrollDirection::HORIZONTAL, Size(180, 0), Point(10, 0)));
      history.undo();
    }
    history.execute(std::make_unique<DeleteCommand>(std::vector{copy}));
    add_rectangle(document, board.m_artboard, Rect(360, 100, 20, 40));
    auto covered = History(document);
    auto scroll = make_scroll(covered, std::vector{find_list(main)},
      ScrollDirection::HORIZONTAL);
    REQUIRE(get_scroll(document, scroll) ==
      ScrollGroup(ScrollDirection::HORIZONTAL, Size(160, 0), Point(0, 0)));
  }

  TEST_CASE("direction") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto scroll = make_scroll(
      history, std::vector{board.m_group}, ScrollDirection::VERTICAL);
    auto command = history.execute(std::make_unique<ScrollGroupCommand>(
      std::vector{scroll}, ScrollDirection::PANNING));
    REQUIRE(command);
    REQUIRE(!command->get_selection());
    REQUIRE(history.get_undo_label() == "Horizontal & Vertical Scroll");
    REQUIRE(get_scroll(document, scroll) ==
      ScrollGroup(ScrollDirection::PANNING, Size(26, 26), Point(2, 2)));
    history.execute(std::make_unique<ScrollGroupCommand>(
      std::vector{scroll}, ScrollDirection::HORIZONTAL));
    REQUIRE(history.get_undo_label() == "Horizontal Scroll");
    REQUIRE(get_scroll(document, scroll) ==
      ScrollGroup(ScrollDirection::HORIZONTAL, Size(26, 0), Point(2, 0)));
    REQUIRE(get_local_bounds(document, scroll) == Rect(2, 0, 26, 30));
    REQUIRE(get_world_bounds(document, board.m_face) ==
      Rect(300, 150, 30, 30));
  }

  TEST_CASE("stack_background") {
    for(auto direction : {ScrollDirection::HORIZONTAL,
        ScrollDirection::VERTICAL, ScrollDirection::PANNING}) {
      auto document = Document();
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_stack = Stack(Orientation::VERTICAL);
      group.m_stack->m_padding = Margins(10, 10, 10, 10);
      group.m_stack->m_has_background = true;
      auto stack = transaction.append(
        NodeId(), make_header("Stack", make_translation(100, 100)), group);
      auto background = transaction.append(stack,
        make_header("Background", make_translation(-10, -10)),
        make_rectangle_shape(120, 110));
      auto lower = transaction.append(stack,
        make_header("Lower", make_translation(0, 50)),
        make_rectangle_shape(100, 40));
      auto upper = transaction.append(
        stack, make_header("Upper"), make_rectangle_shape(100, 40));
      auto payload = *document.get(stack).get_group();
      payload.m_stack->m_spacing.emplace(upper, 10);
      transaction.replace_payload(stack, payload);
      transaction.commit();
      document.clear_history();
      auto history = History(document);
      auto places = std::vector<Matrix>();
      for(auto& id : {background, lower, upper}) {
        places.push_back(get_world_transform(document, id));
      }
      auto require_kept = [&] {
        REQUIRE(get_world_transform(document, background) == places[0]);
        REQUIRE(get_world_transform(document, lower) == places[1]);
        REQUIRE(get_world_transform(document, upper) == places[2]);
        auto& layout = *document.get(stack).get_group()->m_stack;
        REQUIRE(layout.m_has_background);
        REQUIRE(layout.m_padding == Margins(10, 10, 10, 10));
      };
      auto scroll = make_scroll(history, std::vector{background}, direction);
      REQUIRE(document.get(stack).m_children ==
        std::vector({scroll, lower, upper}));
      require_kept();
      history.undo();
      require_kept();
      history.redo();
      require_kept();
      history.execute(
        make_bounds_command(document, upper, Rect(0, 0, 100, 60)));
      REQUIRE(document.get(stack).m_children.front() == scroll);
      REQUIRE(document.get(stack).get_group()->m_stack->m_has_background);
      REQUIRE(get_world_transform(document, background) == places[0]);
      REQUIRE(get_world_transform(document, upper) == places[2]);
      REQUIRE(get_world_transform(document, lower) ==
        make_translation(100, 170));
      history.undo();
      history.execute(std::make_unique<UngroupCommand>(std::vector{scroll}));
      REQUIRE(document.get(stack).m_children ==
        std::vector({background, lower, upper}));
      require_kept();
    }
  }

  TEST_CASE("ungroup") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto scroll = make_scroll(
      history, std::vector{board.m_group}, ScrollDirection::VERTICAL);
    auto command = history.execute(std::make_unique<ScrollGroupCommand>(
      std::vector{scroll}, ScrollDirection::VERTICAL));
    REQUIRE(history.get_undo_label() == "Vertical Scroll");
    REQUIRE(!document.find(scroll));
    REQUIRE(document.get(board.m_group).m_parent == board.m_artboard);
    REQUIRE(get_transform(document, board.m_group) ==
      make_translation(200, 100));
    REQUIRE(command->get_selection() == std::vector{board.m_group});
    history.undo();
    REQUIRE(is_ungroupable(document, scroll));
    history.execute(std::make_unique<UngroupCommand>(std::vector{scroll}));
    REQUIRE(history.get_undo_label() == "Ungroup");
    REQUIRE(!document.find(scroll));
    REQUIRE(get_world_bounds(document, board.m_face) ==
      Rect(300, 150, 30, 30));
  }

  TEST_CASE("constraints") {
    auto document = Document();
    auto board = build_board(document);
    {
      auto transaction = Transaction(document);
      auto face = document.get(board.m_face).m_header;
      face.m_constraints.m_left = true;
      face.m_constraints.m_width = true;
      transaction.replace_header(face);
      auto rectangle = document.get(board.m_rectangle).m_header;
      rectangle.m_constraints.m_is_custom = true;
      rectangle.m_constraints.m_left = true;
      transaction.replace_header(rectangle);
      transaction.commit();
    }
    auto history = History(document);
    make_scroll(history, std::vector{board.m_group, board.m_rectangle},
      ScrollDirection::HORIZONTAL);
    REQUIRE(document.get(board.m_face).m_header.m_constraints ==
      Constraints());
    auto& custom = document.get(board.m_rectangle).m_header.m_constraints;
    REQUIRE(custom.m_is_custom);
    REQUIRE(custom.m_left);
    history.undo();
    auto scroll = make_scroll(
      history, std::vector{board.m_text}, ScrollDirection::VERTICAL);
    auto expected = Constraints();
    expected.m_width = true;
    expected.m_height = true;
    REQUIRE(document.get(scroll).m_header.m_constraints == expected);
    auto pasteboard = Document();
    build_board(pasteboard);
    auto loose =
      add_rectangle(pasteboard, NodeId(), Rect(600, 400, 100, 100));
    auto pasteboard_history = History(pasteboard);
    auto canvas = make_scroll(
      pasteboard_history, std::vector{loose}, ScrollDirection::VERTICAL);
    expected.m_right = true;
    expected.m_bottom = true;
    REQUIRE(pasteboard.get(canvas).m_header.m_constraints == expected);
  }

  TEST_CASE("viewport") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto scroll = make_scroll(
      history, std::vector{board.m_group}, ScrollDirection::VERTICAL);
    history.execute(std::make_unique<SetScrollViewportCommand>(
      scroll, Rect(5, 7, 50, 20)));
    REQUIRE(history.get_undo_label() == "Resize Scroll Group");
    REQUIRE(get_scroll(document, scroll) ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 20), Point(0, 7)));
    REQUIRE(get_world_bounds(document, board.m_face) ==
      Rect(300, 150, 30, 30));
    REQUIRE_THROWS_AS(history.execute(std::make_unique<
      SetScrollViewportCommand>(board.m_face, Rect(0, 0, 10, 10))),
      std::invalid_argument);
  }

  TEST_CASE("registry") {
    auto document = Document();
    auto board = build_board(document);
    auto registry = CommandRegistry();
    add_scroll_group_commands(registry);
    for(auto name : {"object.scroll_group.horizontal",
        "object.scroll_group.vertical", "object.scroll_group.panning"}) {
      REQUIRE(!registry.make(name, document, {}));
      REQUIRE(!registry.make(name, document, {board.m_artboard}));
      REQUIRE(!registry.make(
        name, document, {board.m_artboard, board.m_rectangle}));
      REQUIRE(registry.make(name, document, {board.m_rectangle}));
    }
    auto history = History(document);
    history.execute(registry.make(
      "object.scroll_group.panning", document, {board.m_rectangle}));
    REQUIRE(history.get_undo_label() == "Horizontal & Vertical Scroll");
  }
}
