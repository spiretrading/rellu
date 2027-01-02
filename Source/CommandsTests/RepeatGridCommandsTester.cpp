#include <ranges>
#include <string>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/CommandRegistry.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/EffectCommands.hpp"
#include "Rellu/Commands/History.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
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
    transaction.append(board.m_group, make_header("Face"),
      make_rectangle_shape(30, 30));
    transaction.commit();
    document.clear_history();
    return board;
  }

  const RepeatGrid& get_grid(const Document& document, const NodeId& id) {
    return *document.get(id).get_group()->m_repeat_grid;
  }

  Point get_offset(const Document& document, const NodeId& id) {
    auto transform = get_transform(document, id);
    return Point(transform.m_tx, transform.m_ty);
  }

  std::int64_t count_nodes(const Document& document) {
    auto count = std::int64_t(0);
    document.get_nodes().for_each([&] (const auto&) { ++count; });
    return count;
  }

  NodeId make_grid(History& history, const Board& board) {
    auto command = history.execute(std::make_unique<RepeatGridCommand>(
      std::vector{board.m_rectangle, board.m_text}));
    return static_cast<const RepeatGridCommand&>(*command).get_grid();
  }
}

TEST_SUITE("RepeatGridCommands") {
  TEST_CASE("make") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    REQUIRE(history.get_undo_label() == "Make Repeat Grid");
    auto& node = document.get(grid);
    REQUIRE(node.m_header.m_name == "Repeat Grid 1");
    REQUIRE(node.m_parent == board.m_artboard);
    REQUIRE(get_transform(document, grid) == make_translation(10, 10));
    REQUIRE(get_grid(document, grid) ==
      RepeatGrid(Size(40, 40), 20, 20, 1, 1, Size(40, 40)));
    REQUIRE(node.m_children.size() == 1);
    auto cell = node.m_children.front();
    REQUIRE(get_transform(document, cell) == make_translation(-10, -10));
    REQUIRE(document.get(cell).m_header.m_name.empty());
    REQUIRE(document.get(cell).m_header.m_is_naming_disabled);
    REQUIRE(document.get(cell).m_children ==
      std::vector{board.m_rectangle, board.m_text});
    REQUIRE(get_world_bounds(document, board.m_rectangle) ==
      Rect(110, 60, 40, 20));
    REQUIRE(is_repeat_grid(document, grid));
    history.undo();
    REQUIRE(!document.find(grid));
    REQUIRE(document.get(board.m_rectangle).m_parent == board.m_artboard);
    auto group = history.execute(std::make_unique<RepeatGridCommand>(
      std::vector{board.m_group}));
    auto card = static_cast<const RepeatGridCommand&>(*group).get_grid();
    REQUIRE(document.get(card).m_children == std::vector{board.m_group});
    REQUIRE(!document.get(board.m_group).m_header.m_is_naming_disabled);
    REQUIRE(get_world_bounds(document, board.m_group) ==
      Rect(300, 150, 30, 30));
  }

  TEST_CASE("make_with_rounding_error") {
    auto document = Document();
    auto board = build_board(document);
    auto outline = Path();
    outline.move_to(Point(4.3, 0));
    outline.line_to(Point(8.3, 0));
    outline.line_to(Point(8.3, 6));
    outline.line_to(Point(4.3, 6));
    outline.close();
    auto shape = Shape();
    shape.m_geometry = PathShape(Shared(outline), FillRule::NON_ZERO);
    auto icon = NodeId();
    {
      auto transaction = Transaction(document);
      icon = transaction.append(board.m_artboard, make_header("Icon"), shape);
      transaction.commit();
    }
    auto history = History(document);
    auto command = history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{icon}));
    auto grid = static_cast<const RepeatGridCommand&>(*command).get_grid();
    REQUIRE(get_grid(document, grid).m_cell_size == Size(4, 6));
  }

  TEST_CASE("make_from_styled_group") {
    auto document = Document();
    auto board = build_board(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(board.m_group).m_header;
      header.m_has_custom_name = true;
      transaction.replace_header(header);
      header = document.get(board.m_rectangle).m_header;
      header.m_is_visible = false;
      transaction.replace_header(header);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto named = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_group}))).
        get_grid();
    REQUIRE(document.get(named).m_header.m_name == "Card");
    REQUIRE(document.get(named).m_header.m_has_custom_name);
    REQUIRE(document.get(named).m_children == std::vector{board.m_group});
    history.undo();
    {
      auto header = document.get(board.m_group).m_header;
      header.m_opacity = 0.5;
      auto transaction = Transaction(document);
      transaction.replace_header(header);
      transaction.commit();
    }
    auto wrapped = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_group}))).
        get_grid();
    REQUIRE(document.get(wrapped).m_header.m_name == "Repeat Grid 1");
    auto cell = document.get(wrapped).m_children.front();
    REQUIRE(cell != board.m_group);
    REQUIRE(document.get(cell).m_children == std::vector{board.m_group});
    history.execute(std::make_unique<RepeatGridCommand>(
      std::vector{board.m_rectangle}));
    REQUIRE(document.get(board.m_rectangle).m_header.m_is_visible);
  }

  TEST_CASE("make_from_layout_group") {
    auto document = Document();
    auto board = build_board(document);
    auto stack = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_stack = Stack(Orientation::VERTICAL);
      stack = transaction.append(board.m_artboard,
        make_header("Rows", make_translation(200, 200)), group);
      transaction.append(stack, make_header("Row"),
        make_rectangle_shape(30, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{stack}))).get_grid();
    REQUIRE(document.get(grid).m_children == std::vector{stack});
    REQUIRE(get_transform(document, grid) == make_translation(200, 200));
    REQUIRE(get_transform(document, stack) == Matrix());
    REQUIRE(document.get(stack).get_group()->m_stack);
  }

  TEST_CASE("make_from_background") {
    auto document = Document();
    auto board = build_board(document);
    auto build = [&] (bool is_stacked, int count, bool is_grouped) {
      auto transaction = Transaction(document);
      auto group = Group();
      if(is_stacked) {
        group.m_stack = Stack(Orientation::HORIZONTAL);
        group.m_stack->m_padding = Margins(10, 10, 10, 10);
        group.m_stack->m_has_background = true;
      } else {
        group.m_padding = Padding(Margins(10, 10, 10, 10), true, true);
      }
      auto row = transaction.append(board.m_artboard,
        make_header("Row", make_translation(0, 100)), group);
      auto size = Size(50 * count + 10, 60);
      if(is_grouped) {
        auto background =
          transaction.append(row, make_header("Background"), Group());
        transaction.append(background, make_header("Plate"),
          make_rectangle_shape(size.m_width, size.m_height));
      } else {
        transaction.append(row, make_header("Background"),
          make_rectangle_shape(size.m_width, size.m_height));
      }
      for(auto i = count - 1; i >= 0; --i) {
        auto header = make_header(
          "Item " + std::to_string(i + 1), make_translation(50 * i + 10, 10));
        header.m_stack_margin = 10;
        transaction.append(row, header, make_rectangle_shape(40, 40));
      }
      transaction.commit();
      document.clear_history();
      return row;
    };
    auto require_grid = [&] (const NodeId& row, std::vector<NodeId> nodes,
        std::size_t index, const std::vector<double>& places) {
      auto history = History(document);
      auto original = document.get(row).m_children;
      auto expected = original;
      std::erase_if(expected, [&] (const auto& id) {
        return std::ranges::contains(nodes, id);
      });
      auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(nodes))).get_grid();
      expected.insert(expected.begin() + index, grid);
      auto require_places = [&] {
        REQUIRE(document.get(row).m_children == expected);
        auto group = document.get(row).get_group();
        if(group->m_stack) {
          REQUIRE(group->m_stack->m_padding == Margins());
          REQUIRE(!group->m_stack->m_has_background);
        } else {
          REQUIRE(*group->m_padding == Padding(Margins(), true));
        }
        auto actual = std::vector<double>();
        for(auto& id : expected) {
          actual.push_back(get_world_bounds(document, id)->m_x - 100);
        }
        REQUIRE(actual == places);
      };
      require_places();
      history.undo();
      REQUIRE(document.get(row).m_children == original);
      history.redo();
      require_places();
    };
    auto row = build(true, 4, false);
    require_grid(row, {document.get(row).m_children[0]}, 1,
      {380, 160, 110, 60, 10});
    row = build(true, 1, false);
    require_grid(row, {document.get(row).m_children[0]}, 1, {80, 10});
    row = build(true, 2, true);
    require_grid(row, {document.get(row).m_children[0]}, 1, {180, 60, 10});
    row = build(true, 4, false);
    auto children = document.get(row).m_children;
    require_grid(row, {children[0], children[1]}, 1, {330, 110, 60, 10});
    row = build(false, 2, false);
    require_grid(row, {document.get(row).m_children[0]}, 0, {0, 60, 10});
  }

  TEST_CASE("resize") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(40, 160)));
    REQUIRE(get_grid(document, grid).m_row_count == 3);
    REQUIRE(get_grid(document, grid).m_size == Size(40, 160));
    auto cells = document.get(grid).m_children;
    REQUIRE(cells.size() == 3);
    REQUIRE(get_offset(document, cells[1]) == Point(-10, 50));
    REQUIRE(get_offset(document, cells[2]) == Point(-10, 110));
    auto copy = document.get(cells[2]).m_children;
    REQUIRE(copy.size() == 2);
    REQUIRE(*document.get(copy[1]).get_text()->m_content == u"Label");
    history.merge(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(100, 160)));
    REQUIRE(history.get_undo_count() == 2);
    cells = document.get(grid).m_children;
    REQUIRE(cells.size() == 6);
    REQUIRE(get_offset(document, cells[1]) == Point(50, -10));
    REQUIRE(get_offset(document, cells[5]) == Point(50, 110));
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(100, 50)));
    REQUIRE(get_grid(document, grid).m_row_count == 1);
    REQUIRE(document.get(grid).m_children.size() == 2);
    history.undo();
    REQUIRE(document.get(grid).m_children == cells);
  }

  TEST_CASE("resize_past_cell_limit") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_group}))).
        get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(45000, 30)));
    REQUIRE(get_grid(document, grid).m_column_count == 800);
    REQUIRE(get_grid(document, grid).m_row_count == 1);
    REQUIRE(get_grid(document, grid).m_size == Size(45000, 30));
    REQUIRE(document.get(grid).m_children.size() == 800);
    history.merge(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(80, 30)));
    REQUIRE(get_grid(document, grid).m_column_count == 2);
    REQUIRE(document.get(grid).m_children.size() == 2);
  }

  TEST_CASE("size_limit") {
    auto grid = RepeatGrid(Size(40, 20), 20, 20, 1, 1, Size(40, 20));
    REQUIRE(limit_repeat_size(grid, Size(180, 20), 1, 2) == Size(180, 20));
    REQUIRE(limit_repeat_size(grid, Size(181, 20), 1, 2) == Size(180, 20));
    REQUIRE(limit_repeat_size(grid, Size(1e12, 20), 1, 2) == Size(180, 20));
    REQUIRE(limit_repeat_size(grid, Size(40, 1e12), 1, 2) == Size(40, 120));
    REQUIRE(limit_repeat_size(grid, Size(640, 420), 1, 8) == Size(180, 120));
    REQUIRE(limit_repeat_size(grid, Size(1e12, 25), 1, 2) == Size(180, 25));
    REQUIRE(limit_repeat_size(grid, Size(1e12, 20), 1, 0) == Size(60, 20));
    grid = RepeatGrid(Size(40, 20), 20, 20, 9, 1, Size(520, 20));
    REQUIRE(limit_repeat_size(grid, Size(100, 20), 1, 0) == Size(100, 20));
    REQUIRE(limit_repeat_size(grid, Size(900, 20), 1, 0) == Size(540, 20));
    grid = RepeatGrid(Size(40, 20), -39, 20, 1, 1, Size(40, 20));
    REQUIRE(limit_repeat_size(grid, Size(90, 20), 1, 2) == Size(40, 20));
    grid = RepeatGrid(Size(0, 0), 0, 0, 1, 1, Size(40, 20));
    REQUIRE(limit_repeat_size(grid, Size(1e12, 20), 1, 0) == Size(1e12, 20));
  }

  TEST_CASE("resize_nested_past_layer_limit") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto outer = make_grid(history, board);
    REQUIRE(count_cell_layers(document, outer) == 3);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(outer, Size(40, 220)));
    REQUIRE(document.get(outer).m_children.size() == 4);
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_rectangle}))).
        get_grid();
    REQUIRE(count_cell_layers(document, grid) == 8);
    auto count = count_nodes(document);
    auto resize = [&] (double width) {
      return std::make_unique<ResizeRepeatGridCommand>(
        grid, Size(width, 20), 47);
    };
    history.execute(resize(1e9));
    REQUIRE(count_nodes(document) == count + 40);
    REQUIRE(document.get(grid).m_children.size() == 6);
    auto size = get_grid(document, grid).m_size;
    REQUIRE(size == Size(360, 20));
    history.undo();
    history.execute(resize(100));
    for(auto width = 150; width != 1000; width += 50) {
      history.merge(resize(width));
    }
    REQUIRE(count_nodes(document) == count + 40);
    REQUIRE(get_grid(document, grid).m_size == size);
    history.merge(resize(40));
    REQUIRE(count_nodes(document) == count);
    history.merge(resize(700));
    REQUIRE(count_nodes(document) == count + 40);
    REQUIRE(get_grid(document, grid).m_size == size);
    history.undo();
    REQUIRE(count_nodes(document) == count);
    REQUIRE(get_grid(document, grid).m_size == Size(40, 20));
  }

  TEST_CASE("merged_nested_growth") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto outer = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(outer, Size(40, 220)));
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_rectangle}))).
        get_grid();
    auto grids = std::vector<NodeId>();
    document.get_nodes().for_each([&] (const auto& node) {
      if(node.get_id() != outer && is_repeat_grid(document, node.get_id())) {
        grids.push_back(node.get_id());
      }
    });
    REQUIRE(grids.size() == 4);
    auto resize = [&] (double height) {
      return std::make_unique<ResizeRepeatGridCommand>(grid, Size(40, height));
    };
    history.execute(resize(60));
    auto previous = std::vector<std::vector<NodeId>>();
    for(auto& id : grids) {
      previous.push_back(document.get(id).m_children);
      REQUIRE(previous.back().size() == 2);
    }
    history.merge(resize(140));
    for(auto i = std::size_t(0); i != grids.size(); ++i) {
      auto children = document.get(grids[i]).m_children;
      REQUIRE(children.size() == 4);
      REQUIRE(children[0] == previous[i][0]);
      REQUIRE(children[1] == previous[i][1]);
      for(auto j = 0; j != 4; ++j) {
        REQUIRE(get_transform(document, children[j]) ==
          get_transform(document, document.get(grid).m_children[j]));
      }
    }
    history.undo();
    for(auto& id : grids) {
      REQUIRE(document.get(id).m_children.size() == 1);
    }
  }

  TEST_CASE("merged_nested_widening") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto outer = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(outer, Size(40, 220)));
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_rectangle}))).
        get_grid();
    auto resize = [&] (double width) {
      return std::make_unique<ResizeRepeatGridCommand>(grid, Size(width, 60));
    };
    history.execute(resize(40));
    history.seal();
    auto grids = std::vector<NodeId>();
    document.get_nodes().for_each([&] (const auto& node) {
      if(node.get_id() != outer && is_repeat_grid(document, node.get_id())) {
        grids.push_back(node.get_id());
      }
    });
    REQUIRE(grids.size() == 4);
    history.execute(resize(100));
    auto previous = std::vector<std::vector<NodeId>>();
    for(auto& id : grids) {
      previous.push_back(document.get(id).m_children);
      REQUIRE(previous.back().size() == 4);
    }
    history.merge(resize(160));
    for(auto i = std::size_t(0); i != grids.size(); ++i) {
      auto children = document.get(grids[i]).m_children;
      REQUIRE(children.size() == 6);
      REQUIRE(children[0] == previous[i][0]);
      REQUIRE(children[1] == previous[i][1]);
      REQUIRE(children[3] == previous[i][2]);
      REQUIRE(children[4] == previous[i][3]);
      for(auto j = 0; j != 6; ++j) {
        REQUIRE(get_transform(document, children[j]) ==
          get_transform(document, document.get(grid).m_children[j]));
      }
    }
    history.undo();
    for(auto& id : grids) {
      REQUIRE(document.get(id).m_children.size() == 2);
    }
  }

  TEST_CASE("known_cell_layers") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    auto resize = [&] {
      return std::make_unique<ResizeRepeatGridCommand>(
        grid, Size(1e9, 40), 30);
    };
    auto command = resize();
    REQUIRE(!command->get_cell_layers());
    auto counted = static_cast<const ResizeRepeatGridCommand*>(
      history.execute(std::move(command)));
    REQUIRE(counted->get_cell_layers() == 3);
    REQUIRE(document.get(grid).m_children.size() == 11);
    history.undo();
    command = resize();
    command->set_cell_layers(10);
    history.execute(std::move(command));
    REQUIRE(document.get(grid).m_children.size() == 4);
  }

  TEST_CASE("resize_in_main_past_layer_limit") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    auto main = static_cast<const MakeComponentCommand&>(*history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{grid}))).
        get_main();
    for(auto i = 0; i != 2; ++i) {
      history.execute(std::make_unique<DuplicateCommand>(
        std::vector{main}, Point(0, 100)));
    }
    auto count = count_nodes(document);
    auto layers = count_cell_layers(document, grid);
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      grid, Size(1e9, 40), layers * 3 + 1));
    REQUIRE(document.get(grid).m_children.size() == 4);
    REQUIRE(count_nodes(document) == count + layers * 3);
    REQUIRE(get_grid(document, grid).m_size == Size(240, 40));
  }

  TEST_CASE("resize_in_nested_copy_past_layer_limit") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto make_component = [&] (const NodeId& node) {
      return static_cast<const MakeComponentCommand&>(*history.execute(
        std::make_unique<MakeComponentCommand>(std::vector{node}))).
          get_main();
    };
    auto duplicate = [&] (const NodeId& node) {
      return static_cast<const DuplicateCommand&>(*history.execute(
        std::make_unique<DuplicateCommand>(
          std::vector{node}, Point(0, 100)))).get_copies().front();
    };
    auto inner = make_component(make_grid(history, board));
    auto group = static_cast<const GroupCommand&>(*history.execute(
      std::make_unique<GroupCommand>(std::vector{duplicate(inner)}))).
        get_group();
    auto main = make_component(group);
    duplicate(main);
    duplicate(main);
    auto grid = document.get(document.get(main).m_children.front()).
      m_children.front();
    REQUIRE(find_rendered_node(document, grid)->get_group()->m_repeat_grid);
    auto count = count_nodes(document);
    auto layers = count_cell_layers(document, grid);
    history.execute(make_instance_edit(document, std::vector{grid},
      std::make_unique<ResizeRepeatGridCommand>(
        grid, Size(1e9, 40), layers * 3 + 1)));
    REQUIRE(document.get(grid).m_children.size() == 4);
    REQUIRE(count_nodes(document) == count + layers * 3);
  }

  TEST_CASE("component_of_nested_grid_in_cell") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto row = NodeId();
    auto label = NodeId();
    auto box = NodeId();
    {
      auto transaction = Transaction(document);
      row = transaction.append(board.m_artboard,
        make_header("Row", make_translation(40, 140)), Group());
      label = transaction.append(row, make_header("Label"), Group());
      transaction.append(label, make_header("Mark"),
        make_rectangle_shape(12, 27));
      box = transaction.append(row,
        make_header("Box", make_translation(66, 0)),
        make_rectangle_shape(20, 27));
      transaction.commit();
    }
    auto make_grid = [&] (const NodeId& node, Size size) {
      auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{node}))).get_grid();
      history.execute(std::make_unique<ResizeRepeatGridCommand>(grid, size));
      return grid;
    };
    auto inner = make_grid(label, Size(44, 27));
    auto outer = make_grid(row, Size(86, 74));
    auto cells = document.get(outer).m_children;
    REQUIRE(cells.size() == 2);
    auto grid = get_grid(document, outer);
    auto main = static_cast<const MakeComponentCommand&>(*history.execute(
      std::make_unique<MakeComponentCommand>(
        std::vector{inner, box}))).get_main();
    auto component =
      document.get(main).get_group()->m_component_instance->m_component;
    REQUIRE(document.get(outer).m_children == cells);
    REQUIRE(get_grid(document, outer) == grid);
    for(auto& cell : cells) {
      auto& children = document.get(cell).m_children;
      REQUIRE(children.size() == 1);
      auto role = document.get(children.front()).get_group();
      REQUIRE(role);
      REQUIRE(role->m_component_instance);
      REQUIRE(role->m_component_instance->m_component == component);
      REQUIRE(document.get(children.front()).m_children.size() == 2);
    }
    history.undo();
    REQUIRE(get_grid(document, outer) == grid);
    REQUIRE(document.get(cells.back()).m_children.size() == 2);
  }

  TEST_CASE("cell_layers_in_states") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(100, 40)));
    auto main = static_cast<const MakeComponentCommand&>(*history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{grid}))).get_main();
    auto component =
      document.get(main).get_group()->m_component_instance->m_component;
    auto copies = std::vector<NodeId>();
    for(auto i = 0; i != 3; ++i) {
      copies.push_back(static_cast<const DuplicateCommand&>(*history.execute(
        std::make_unique<DuplicateCommand>(
          std::vector{main}, Point(0, 100)))).get_copies().front());
    }
    auto state = static_cast<const AddStateCommand&>(*history.execute(
      std::make_unique<AddStateCommand>(
        component, "Hover", StateKind::HOVER))).get_state();
    history.execute(std::make_unique<SetInstanceStateCommand>(
      std::vector{copies[0]}, state));
    auto own = std::vector<NodeId>();
    for(auto i = 0; i != 2; ++i) {
      own.push_back(document.get(copies[i]).m_children.front());
      history.execute(make_instance_edit(document, std::vector{own.back()},
        std::make_unique<SetRepeatGridSpacingCommand>(
          std::vector{own.back()}, Orientation::HORIZONTAL, 25)));
      REQUIRE(is_repeat_grid(document, own.back()));
    }
    for(auto& shown : {state, StateId()}) {
      history.execute(std::make_unique<SetInstanceStateCommand>(
        std::vector{main}, shown));
      auto id = document.get(main).m_children.front();
      auto count = count_nodes(document);
      auto layers = count_cell_layers(document, id);
      auto cells = document.get(id).m_children.size();
      history.execute(make_instance_edit(document, std::vector{id},
        std::make_unique<ResizeRepeatGridCommand>(id, Size(280, 40))));
      auto added = static_cast<std::int64_t>(
        document.get(id).m_children.size() - cells);
      REQUIRE(added == 3);
      REQUIRE(count_nodes(document) - count == added * layers);
      history.undo();
    }
  }

  TEST_CASE("shared_layer_limit") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto first = make_grid(history, board);
    auto second = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_group}))).
        get_grid();
    auto count = count_nodes(document);
    history.execute(std::make_unique<CompositeCommand>("Resize",
      make_repeat_grid_resizes(document, std::vector{first, second},
        Orientation::VERTICAL, 1e9, 24)));
    REQUIRE(get_grid(document, first).m_size == Size(40, 300));
    REQUIRE(get_grid(document, second).m_size == Size(30, 350));
    REQUIRE(count_nodes(document) == count + 24);
  }

  TEST_CASE("edit_grid_past_cell_limit") {
    auto document = Document();
    auto grid = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = Group();
      payload.m_repeat_grid =
        RepeatGrid(Size(20, 10), 10, 10, 900, 1, Size(26990, 10));
      grid = transaction.append(NodeId(), make_header("Grid"), payload);
      for(auto i = 0; i != 900; ++i) {
        transaction.append(grid, make_header("", make_translation(i * 30, 0)),
          make_rectangle_shape(20, 10));
      }
      transaction.commit();
    }
    auto history = History(document);
    history.execute(std::make_unique<SetRepeatGridSpacingCommand>(
      std::vector{grid}, Orientation::HORIZONTAL, 5));
    REQUIRE(get_grid(document, grid).m_column_count == 900);
    REQUIRE(document.get(grid).m_children.size() == 900);
    history.undo();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(25490, 10)));
    REQUIRE(get_grid(document, grid).m_column_count == 800);
    REQUIRE(get_grid(document, grid).m_size == Size(25490, 10));
    REQUIRE(document.get(grid).m_children.size() == 800);
    history.undo();
    REQUIRE(document.get(grid).m_children.size() == 900);
  }

  TEST_CASE("group_cell") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(40, 160)));
    auto cells = document.get(grid).m_children;
    REQUIRE(cells.size() == 3);
    auto positions = std::vector<Matrix>();
    for(auto& cell : cells) {
      positions.push_back(get_world_transform(document, cell));
    }
    auto group = static_cast<const GroupCommand&>(*history.execute(
      std::make_unique<GroupCommand>(std::vector{cells[1]}))).get_group();
    REQUIRE(document.get(cells[1]).m_parent == group);
    for(auto i = std::size_t(0); i != cells.size(); ++i) {
      REQUIRE(get_world_transform(document, cells[i]) == positions[i]);
    }
    history.undo();
    history.execute(
      std::make_unique<GroupCommand>(std::vector{cells[1], cells[2]}));
    for(auto i = std::size_t(0); i != cells.size(); ++i) {
      REQUIRE(get_world_transform(document, cells[i]) == positions[i]);
    }
  }

  TEST_CASE("spacing") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(40, 160)));
    history.execute(std::make_unique<SetRepeatGridSpacingCommand>(
      std::vector{grid}, Orientation::VERTICAL, 5));
    REQUIRE(history.get_undo_label() == "Spacing");
    REQUIRE(get_grid(document, grid).m_row_spacing == 5);
    REQUIRE(get_grid(document, grid).m_size == Size(40, 130));
    auto& cells = document.get(grid).m_children;
    REQUIRE(get_offset(document, cells[1]) == Point(-10, 35));
    REQUIRE(get_offset(document, cells[2]) == Point(-10, 80));
    history.merge(std::make_unique<SetRepeatGridSpacingCommand>(
      std::vector{grid}, Orientation::VERTICAL, -100));
    REQUIRE(get_grid(document, grid).m_row_spacing == -39);
    REQUIRE(history.get_undo_count() == 3);
  }

  TEST_CASE("ungroup") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    REQUIRE(!make_ungroup_grid_command(document,
      std::vector{grid, board.m_group}));
    auto command = make_ungroup_grid_command(document, std::vector{grid});
    REQUIRE(command->get_label() == "Ungroup Grid");
    auto cell = document.get(grid).m_children.front();
    auto ungrouped = require_undoable(history, std::move(command));
    REQUIRE(!document.find(grid));
    REQUIRE(ungrouped->get_selection() == std::vector{cell});
    REQUIRE(document.get(cell).m_parent == board.m_artboard);
    REQUIRE(!document.get(cell).m_header.m_is_naming_disabled);
    REQUIRE(document.get(cell).m_header.m_name == "Group 1");
    REQUIRE(get_world_transform(document, board.m_rectangle) ==
      make_translation(110, 60));
    auto registry = CommandRegistry();
    add_standard_commands(registry);
    history.undo();
    REQUIRE(registry.make("object.ungroup", document, std::vector{grid})->
      get_label() == "Ungroup Grid");
    auto other = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_group}))).
        get_grid();
    REQUIRE(registry.make("object.ungroup", document,
      std::vector{grid, other})->get_label() == "Ungroup Grids");
  }

  TEST_CASE("ungroup_single_layer_cells") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_rectangle}))).
        get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(160, 20)));
    auto& cells = document.get(grid).m_children;
    REQUIRE(cells.size() == 3);
    auto layers = std::vector<NodeId>();
    for(auto& cell : cells) {
      layers.push_back(document.get(cell).m_children.front());
    }
    auto command = require_undoable(history,
      std::make_unique<UngroupGridCommand>(std::vector{grid}));
    REQUIRE(!document.find(grid));
    REQUIRE(command->get_selection() == layers);
    for(auto i = std::size_t(0); i != layers.size(); ++i) {
      REQUIRE(document.get(layers[i]).m_parent == board.m_artboard);
      REQUIRE(get_world_transform(document, layers[i]) ==
        make_translation(110 + 60 * static_cast<double>(i), 60));
    }
  }

  TEST_CASE("cell_drawn_when_made") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto stroke = StrokeEdit();
    stroke.m_width = 3;
    stroke.m_alignment = StrokeAlignment::OUTSIDE;
    history.execute(std::make_unique<SetStrokeCommand>(
      std::vector{board.m_rectangle}, stroke));
    auto stroked = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_rectangle}))).
        get_grid();
    REQUIRE(get_transform(document, stroked) == make_translation(7, 7));
    REQUIRE(get_grid(document, stroked) ==
      RepeatGrid(Size(46, 26), 20, 20, 1, 1, Size(46, 26)));
    REQUIRE(get_world_bounds(document, board.m_rectangle) ==
      Rect(110, 60, 40, 20));
    history.undo();
    history.undo();
    auto shadow = EffectEdit();
    shadow.m_x = 4;
    shadow.m_y = 6;
    shadow.m_blur = 8;
    history.execute(std::make_unique<SetEffectCommand>(
      std::vector{board.m_rectangle}, EffectKind::DROP_SHADOW, shadow));
    auto shadowed = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_rectangle}))).
        get_grid();
    REQUIRE(get_transform(document, shadowed) == make_translation(-10, -8));
    REQUIRE(get_grid(document, shadowed) ==
      RepeatGrid(Size(88, 68), 20, 20, 1, 1, Size(88, 68)));
    REQUIRE(get_world_bounds(document, board.m_rectangle) ==
      Rect(110, 60, 40, 20));
  }

  TEST_CASE("cell_measured_as_laid_out") {
    auto document = Document();
    auto board = build_board(document);
    {
      auto transaction = Transaction(document);
      auto shape = *document.get(board.m_rectangle).get_shape();
      shape.m_geometry = RectangleShape(Rect(0, 0, 11.000001, 11.000001));
      transaction.replace_payload(board.m_rectangle, std::move(shape));
      transaction.commit();
    }
    auto history = History(document);
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_rectangle}))).
        get_grid();
    auto made = get_grid(document, grid);
    REQUIRE(made.m_cell_size == Size(11, 11));
    REQUIRE(made.m_column_spacing == 20);
    auto command = RepeatGridCommand(std::vector{board.m_rectangle});
    REQUIRE(history.undo());
    auto transaction = Transaction(document);
    command.apply(document, transaction);
    transaction.commit();
    REQUIRE(get_grid(document, command.get_grid()).m_cell_size ==
      made.m_cell_size);
  }

  TEST_CASE("cell_draw_bounds") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_rectangle}))).
        get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(160, 20)));
    auto stroke = StrokeEdit();
    stroke.m_width = 5;
    stroke.m_alignment = StrokeAlignment::OUTSIDE;
    require_undoable(history, std::make_unique<SetStrokeCommand>(
      std::vector{board.m_rectangle}, stroke));
    REQUIRE(get_grid(document, grid).m_cell_size == Size(50, 30));
    REQUIRE(get_grid(document, grid).m_column_spacing == 10);
    REQUIRE(get_grid(document, grid).m_row_spacing == 10);
    auto shadow = EffectEdit();
    shadow.m_x = 0;
    shadow.m_y = 3;
    shadow.m_blur = 3;
    require_undoable(history, std::make_unique<SetEffectCommand>(
      std::vector{board.m_rectangle}, EffectKind::DROP_SHADOW, shadow));
    REQUIRE(get_grid(document, grid).m_cell_size == Size(68, 48));
    REQUIRE(get_grid(document, grid).m_column_spacing == -8);
    REQUIRE(get_grid(document, grid).m_row_spacing == -8);
  }

  TEST_CASE("registry") {
    auto document = Document();
    auto board = build_board(document);
    auto registry = CommandRegistry();
    add_repeat_grid_commands(registry);
    REQUIRE(!registry.make("object.repeat_grid", document, {}));
    REQUIRE(!registry.make(
      "object.repeat_grid", document, std::vector{board.m_artboard}));
    auto command = registry.make(
      "object.repeat_grid", document, std::vector{board.m_rectangle});
    REQUIRE(command->get_label() == "Make Repeat Grid");
    auto history = History(document);
    auto made = history.execute(std::move(command));
    auto grid = static_cast<const RepeatGridCommand&>(*made).get_grid();
    REQUIRE(!registry.make("object.repeat_grid", document, std::vector{grid}));
    auto transaction = Transaction(document);
    auto empty = transaction.append(NodeId(), make_header("Empty"), Group());
    transaction.commit();
    REQUIRE(!registry.make("object.repeat_grid", document, std::vector{empty}));
    REQUIRE(registry.make(
      "object.repeat_grid", document, std::vector{empty, board.m_text}));
  }

  TEST_CASE("text_series") {
    auto document = Document();
    auto board = build_board(document);
    {
      auto transaction = Transaction(document);
      auto text = *document.get(board.m_text).get_text();
      text.m_repeat_data = {u"Label", u"Second", u"Third"};
      transaction.replace_payload(board.m_text, Box<Text>(std::move(text)));
      auto header = document.get(board.m_text).m_header;
      header.m_name = "Label";
      header.m_has_custom_name = false;
      transaction.replace_header(header);
      transaction.commit();
    }
    auto history = History(document);
    auto grid = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(40, 230)));
    auto& cells = document.get(grid).m_children;
    REQUIRE(cells.size() == 4);
    auto get_content = [&] (std::size_t index) {
      auto& cell = document.get(cells[index]);
      return *document.get(cell.m_children.back()).get_text()->m_content;
    };
    REQUIRE(get_content(0) == u"Label");
    REQUIRE(get_content(1) == u"Second");
    REQUIRE(get_content(2) == u"Third");
    REQUIRE(get_content(3) == u"Label");
    auto get_name = [&] (std::size_t index) {
      auto& cell = document.get(cells[index]);
      return document.get(cell.m_children.back()).m_header.m_name;
    };
    REQUIRE(get_name(1) == "Second");
    REQUIRE(get_name(2) == "Third");
    REQUIRE(get_name(3) == "Label");
    auto& copy = *document.get(
      document.get(cells[1]).m_children.back()).get_text();
    REQUIRE(copy.m_runs.size() == 1);
    REQUIRE(copy.m_runs.front().m_length == 6);
    REQUIRE(copy.m_repeat_data.size() == 3);
  }

  TEST_CASE("resize_restores_cells") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    auto original = document.get(grid).m_children;
    REQUIRE(history.merge(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(40, 230))));
    auto cells = document.get(grid).m_children;
    REQUIRE(cells.size() == 4);
    REQUIRE(history.merge(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(40, 100))));
    REQUIRE(document.get(grid).m_children.size() == 2);
    REQUIRE(history.merge(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(40, 230))));
    REQUIRE(document.get(grid).m_children == cells);
    auto& cell = document.get(cells.back());
    REQUIRE(cell.m_children.size() == 2);
    REQUIRE(document.get(cell.m_children.back()).get_text());
    REQUIRE(history.undo());
    REQUIRE(document.get(grid).m_children == original);
  }

  TEST_CASE("resize_without_new_cells") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(310, 300)));
    auto count = 0;
    history.set_text_measurer([&] (const Text&) {
      ++count;
      return Rect(0, 0, 40, 20);
    });
    auto cells = document.get(grid).m_children;
    REQUIRE(cells.size() > 4);
    auto offset = get_offset(document, cells.back());
    history.seal();
    history.hold_settling();
    for(auto step = 1; step != 4; ++step) {
      REQUIRE(history.merge(std::make_unique<ResizeRepeatGridCommand>(
        grid, Size(310 + step, 300))));
    }
    REQUIRE(count == 0);
    history.release_settling();
    REQUIRE(document.get(grid).m_children == cells);
    REQUIRE(get_offset(document, cells.back()) == offset);
    REQUIRE(get_grid(document, grid).m_size == Size(313, 300));
    REQUIRE(history.undo());
    REQUIRE(get_grid(document, grid).m_size == Size(310, 300));
  }

  TEST_CASE("resize_in_main_with_many_copies") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(300, 300)));
    auto group = static_cast<const GroupCommand&>(*history.execute(
      std::make_unique<GroupCommand>(std::vector{grid}))).get_group();
    auto main = static_cast<const MakeComponentCommand&>(*history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{group}))).get_main();
    auto copies = std::vector<NodeId>();
    for(auto i = 0; i != 10; ++i) {
      copies.push_back(static_cast<const DuplicateCommand&>(*history.execute(
        std::make_unique<DuplicateCommand>(std::vector{main},
          Point(0, 400 * (i + 1))))).get_copies().front());
    }
    auto get_cells = [&] (const NodeId& instance) {
      auto grid = document.get(instance).m_children.front();
      return document.get(grid).m_children;
    };
    auto get_role_size = [&] (const NodeId& instance) {
      return document.get(instance).get_group()->m_component_instance->m_size;
    };
    auto text = document.get(get_cells(copies.back()).front()).
      m_children.back();
    history.execute(make_instance_edit(document, std::vector{text},
      std::make_unique<EditTextCommand>(text, make_text(u"Own"))));
    history.seal();
    auto count = get_cells(main).size();
    auto size = get_role_size(main);
    auto before = take_snapshot(document);
    auto resize = [&] (Size size) {
      REQUIRE(history.merge(
        std::make_unique<ResizeRepeatGridCommand>(grid, size)));
      auto cells = get_cells(main).size();
      for(auto& copy : copies) {
        REQUIRE(get_cells(copy).size() == cells);
      }
      REQUIRE(*document.get(text).get_text()->m_content == u"Own");
      return cells;
    };
    history.hold_settling();
    auto smaller = resize(Size(100, 300));
    REQUIRE(smaller < count);
    REQUIRE(resize(Size(100, 60)) < smaller);
    REQUIRE(resize(Size(100, 300)) == smaller);
    history.release_settling();
    REQUIRE(get_role_size(main).m_width < size.m_width);
    for(auto& copy : copies) {
      REQUIRE(get_role_size(copy).m_width < size.m_width);
    }
    auto after = take_snapshot(document);
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(history.redo());
    REQUIRE(take_snapshot(document) == after);
  }

  TEST_CASE("added_layer_in_main_with_many_copies") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(300, 300)));
    auto main = static_cast<const MakeComponentCommand&>(*history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{grid}))).get_main();
    auto copies = std::vector<NodeId>();
    for(auto i = 0; i != 10; ++i) {
      copies.push_back(static_cast<const DuplicateCommand&>(*history.execute(
        std::make_unique<DuplicateCommand>(std::vector{main},
          Point(0, 400 * (i + 1))))).get_copies().front());
    }
    auto get_cells = [&] (const NodeId& instance) {
      return document.get(document.get(instance).m_children.front()).
        m_children;
    };
    auto insert = [&] (const NodeId& parent) {
      return std::make_unique<InsertNodeCommand>("Rectangle", parent,
        make_header("Added"), make_rectangle_shape(5, 5));
    };
    auto changed = get_cells(copies.back()).front();
    history.execute(
      make_instance_edit(document, std::vector{changed}, insert(changed)));
    auto cells = get_cells(main);
    auto count = document.get(cells.front()).m_children.size();
    auto own_count = document.get(changed).m_children.size();
    REQUIRE(own_count == count + 1);
    auto before = take_snapshot(document);
    auto modifications = document.get_modification_count();
    history.execute(insert(cells[1]));
    modifications = document.get_modification_count() - modifications;
    REQUIRE(get_cells(main) == cells);
    for(auto& cell : cells) {
      REQUIRE(document.get(cell).m_children.size() == count + 1);
    }
    for(auto& copy : copies) {
      REQUIRE(get_cells(copy).size() == cells.size());
      for(auto& cell : get_cells(copy)) {
        REQUIRE(document.get(cell).m_children.size() ==
          (copy == copies.back() ? own_count : count) + 1);
      }
    }
    REQUIRE(modifications < 5 * copies.size() * cells.size());
    auto after = take_snapshot(document);
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(history.redo());
    REQUIRE(take_snapshot(document) == after);
  }

  TEST_CASE("added_layer_in_empty_group_of_main") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto grid = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(100, 100)));
    auto insert = [&] (const NodeId& parent, const Payload& payload) {
      return std::make_unique<InsertNodeCommand>(
        "Layer", parent, make_header("Added"), payload);
    };
    auto main = static_cast<const MakeComponentCommand&>(*history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{grid}))).get_main();
    auto copy = static_cast<const DuplicateCommand&>(*history.execute(
      std::make_unique<DuplicateCommand>(
        std::vector{main}, Point(0, 400)))).get_copies().front();
    history.execute(
      insert(document.get(grid).m_children.front(), Group()));
    auto component =
      get_instance_role(document.get(main))->m_component;
    auto master =
      document.get_resources().m_components.at(component).m_master;
    auto get_group = [&] (const NodeId& root, std::size_t index) {
      auto cell = find_rendered_node(
        document, document.get(root).m_children.front())->m_children[index];
      return find_rendered_node(document, cell)->m_children.back();
    };
    auto require_cells = [&] (const NodeId& root, std::size_t count,
        const Size& size) {
      auto grid = find_rendered_node(
        document, document.get(root).m_children.front());
      REQUIRE(grid->get_group()->m_repeat_grid->m_cell_size == size);
      REQUIRE(grid->m_children.size() == 4);
      for(auto i = std::size_t(0); i != grid->m_children.size(); ++i) {
        REQUIRE(find_rendered_node(
          document, get_group(root, i))->m_children.size() == count);
      }
    };
    auto shape = make_rectangle_shape(60, 70);
    auto before = take_snapshot(document);
    history.execute(insert(get_group(main, 1), shape));
    for(auto& root : {main, master, copy}) {
      require_cells(root, 1, Size(60, 70));
    }
    auto after = take_snapshot(document);
    REQUIRE(history.undo());
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(history.redo());
    REQUIRE(take_snapshot(document) == after);
    REQUIRE(history.undo());
    auto group = get_group(copy, 1);
    history.execute(make_instance_edit(
      document, std::vector{group}, insert(group, shape)));
    require_cells(copy, 1, Size(60, 70));
    require_cells(main, 0, Size(40, 40));
    require_cells(master, 0, Size(40, 40));
  }

  TEST_CASE("dropped_series") {
    auto document = Document();
    auto board = build_board(document);
    {
      auto transaction = Transaction(document);
      auto header = document.get(board.m_rectangle).m_header;
      header.m_has_custom_name = false;
      transaction.replace_header(header);
      auto label = document.get(board.m_text).m_header;
      label.m_has_custom_name = false;
      transaction.replace_header(label);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto grid = make_grid(history, board);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(40, 160)));
    auto cells = document.get(grid).m_children;
    REQUIRE(cells.size() == 3);
    auto child = [&] (std::size_t cell, std::size_t index) {
      return document.get(cells[cell]).m_children[index];
    };
    require_undoable(history, std::make_unique<TextSeriesCommand>(
      child(1, 1), std::vector<std::u16string>{u"A", u"", u"B"}));
    REQUIRE(history.get_undo_label() == "Import");
    auto content = [&] (std::size_t cell) {
      return *document.get(child(cell, 1)).get_text()->m_content;
    };
    REQUIRE(content(0) == u"A");
    REQUIRE(content(1) == u"B");
    REQUIRE(content(2) == u"A");
    REQUIRE(document.get(child(1, 1)).m_header.m_name == "B");
    REQUIRE(document.get(child(2, 1)).get_text()->m_repeat_data ==
      std::vector<std::u16string>{u"A", u"B"});
    auto make_image = [] (std::byte value) {
      auto image = ImageResource();
      image.m_id = generate_node_id();
      image.m_media_type = "image/png";
      image.m_data = Shared(std::vector<std::byte>{value});
      return image;
    };
    auto first = make_image(std::byte(1));
    auto second = make_image(std::byte(2));
    auto fill_with = [] (const ImageResource& image) {
      auto fill = ImageFill();
      fill.m_image = image.m_id;
      fill.m_size = Size(10, 10);
      fill.m_scale_behavior = ScaleBehavior::COVER;
      return Fill(fill);
    };
    require_undoable(history, std::make_unique<ImageSeriesCommand>(
      child(1, 0), std::vector{fill_with(first), fill_with(second)},
      std::vector{first, second}, "photo"));
    REQUIRE(document.get_resources().m_images.size() == 2);
    auto fill = [&] (std::size_t cell) {
      return document.get(child(cell, 0)).get_shape()->m_style.m_fill;
    };
    REQUIRE(fill(0) == fill_with(first));
    REQUIRE(fill(1) == fill_with(second));
    REQUIRE(fill(2) == fill_with(first));
    REQUIRE(document.get(child(1, 0)).m_header.m_name == "photo");
    REQUIRE(document.get(child(1, 0)).m_header.m_has_custom_name);
    REQUIRE(document.get(child(1, 0)).m_header.m_has_external_name);
    REQUIRE(document.get(child(0, 0)).get_shape()->m_repeat_fills.size() == 2);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(40, 220)));
    cells = document.get(grid).m_children;
    REQUIRE(fill(3) == fill_with(second));
    history.undo();
    history.undo();
    cells = document.get(grid).m_children;
    auto third = make_image(std::byte(3));
    history.execute(std::make_unique<ImageSeriesCommand>(child(0, 0),
      std::vector{fill_with(first)}, std::vector{first}, std::string()));
    REQUIRE(fill(0) == fill_with(first));
    REQUIRE(fill(1) == fill_with(first));
    REQUIRE(fill(2) == fill_with(first));
    REQUIRE(document.get(child(0, 0)).get_shape()->m_repeat_fills.empty());
    history.execute(std::make_unique<ImageSeriesCommand>(child(1, 0),
      std::vector{fill_with(third)}, std::vector{third}, std::string()));
    REQUIRE(fill(1) == fill_with(third));
    REQUIRE(fill(2) == fill_with(first));
  }

  TEST_CASE("cell_text_edit") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto command = history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_text}));
    auto grid = static_cast<const RepeatGridCommand&>(*command).get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(140, 20)));
    auto cells = document.get(grid).m_children;
    REQUIRE(cells.size() == 3);
    auto get_text = [&] (std::size_t index) -> const Text& {
      return *document.get(
        document.get(cells[index]).m_children.back()).get_text();
    };
    auto edited = replace_text(get_text(1), TextRange(0, 5), u"hi");
    history.execute(std::make_unique<EditTextCommand>(
      document.get(cells[1]).m_children.back(), std::move(edited)));
    REQUIRE(*get_text(0).m_content == u"Label");
    REQUIRE(*get_text(1).m_content == u"hi");
    REQUIRE(*get_text(2).m_content == u"Label");
    for(auto i = std::size_t(0); i != cells.size(); ++i) {
      REQUIRE(get_text(i).m_repeat_data.empty());
      REQUIRE(document.get(cells[i]).m_header.m_name.empty());
    }
  }

  TEST_CASE("nested_cell_edit") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto measurer = [] (const Text& text) {
      auto width = 0.0;
      for(auto character : *text.m_content) {
        width += character == u'C' ? 13 : 12;
      }
      return Rect(0, 0, width, text.m_base_style.m_font.m_size + 8);
    };
    history.set_text_measurer(measurer);
    auto letter = NodeId();
    {
      auto text = make_text(u"a");
      text.m_frame = PositionedFrame();
      text.m_base_style.m_font.m_size = 20;
      text.m_runs.front().m_style = text.m_base_style;
      auto transaction = Transaction(document);
      letter = transaction.append(board.m_artboard,
        make_header("Letter", make_translation(10, 100)), text);
      transaction.commit();
    }
    auto inner = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{letter}, measurer))).
        get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(inner, Size(44, 28)));
    auto second = document.get(document.get(inner).m_children[1]).
      m_children.front();
    history.execute(std::make_unique<EditTextCommand>(second,
      replace_text(*document.get(second).get_text(), TextRange(0, 1), u"B")));
    auto outer = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(
        std::vector{inner, board.m_rectangle}, measurer))).get_grid();
    auto cell = get_grid(document, outer).m_cell_size;
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      outer, Size(cell.m_width, 2 * cell.m_height + 20)));
    REQUIRE(document.get(outer).m_children.size() == 2);
    auto get_inner = [&] (std::size_t index) {
      for(auto& child :
          document.get(document.get(outer).m_children[index]).m_children) {
        if(is_repeat_grid(document, child)) {
          return child;
        }
      }
      return NodeId();
    };
    auto get_letter = [&] (std::size_t outer_index, std::size_t inner_index) {
      return document.get(document.get(get_inner(outer_index)).
        m_children[inner_index]).m_children.front();
    };
    auto get_content = [&] (std::size_t outer_index, std::size_t inner_index) {
      return *document.get(
        get_letter(outer_index, inner_index)).get_text()->m_content;
    };
    REQUIRE(get_grid(document, get_inner(1)) ==
      RepeatGrid(Size(12, 28), 20, 20, 2, 1, Size(44, 28)));
    auto edited = get_letter(1, 0);
    history.execute(std::make_unique<EditTextCommand>(edited,
      replace_text(*document.get(edited).get_text(), TextRange(0, 1), u"C")));
    for(auto i = std::size_t(0); i != 2; ++i) {
      REQUIRE(get_content(i, 0) == u"C");
      REQUIRE(get_content(i, 1) == u"B");
      REQUIRE(get_grid(document, get_inner(i)) ==
        RepeatGrid(Size(13, 28), 19, 20, 2, 1, Size(44, 28)));
    }
    history.execute(std::make_unique<EditTextCommand>(edited,
      replace_text(*document.get(edited).get_text(), TextRange(0, 1),
        u"aaaa")));
    auto plain = document.get(second).get_text()->m_runs;
    auto bold = TextStyleEdit();
    bold.m_style = "Bold";
    history.execute(std::make_unique<SetTextStyleCommand>(
      edited, TextRange(0, 1), bold));
    for(auto i = std::size_t(0); i != 2; ++i) {
      REQUIRE(get_content(i, 0) == u"aaaa");
      REQUIRE(get_content(i, 1) == u"B");
      REQUIRE(document.get(get_letter(i, 0)).get_text()->m_runs ==
        document.get(edited).get_text()->m_runs);
      REQUIRE(document.get(get_letter(i, 1)).get_text()->m_runs ==
        plain);
      REQUIRE(get_grid(document, get_inner(i)) ==
        RepeatGrid(Size(48, 28), -16, 20, 2, 1, Size(44, 28)));
    }
    auto size = TextStyleEdit();
    size.m_size = 22;
    history.execute(
      std::make_unique<SetTextStyleCommand>(std::vector{edited}, size));
    for(auto i = std::size_t(0); i != 2; ++i) {
      for(auto j = std::size_t(0); j != 2; ++j) {
        REQUIRE(document.get(get_letter(i, j)).get_text()->
          m_base_style.m_font.m_size == 22);
      }
      REQUIRE(get_grid(document, get_inner(i)) ==
        RepeatGrid(Size(48, 30), -16, 18, 2, 1, Size(44, 28)));
    }
    auto insertion = TextInsertion();
    insertion.m_parent = document.get(edited).m_parent;
    insertion.m_header = make_header("zz", make_translation(10, 130));
    history.execute(
      std::make_unique<EditTextCommand>(insertion, make_text(u"zz")));
    for(auto i = std::size_t(0); i != 2; ++i) {
      for(auto j = std::size_t(0); j != 2; ++j) {
        auto& children = document.get(document.get(get_inner(i)).
          m_children[j]).m_children;
        REQUIRE(children.size() == 2);
        REQUIRE(*document.get(children.back()).get_text()->m_content ==
          u"zz");
      }
    }
  }

  TEST_CASE("nested_grid_edit") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto inner = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{board.m_rectangle}))).
        get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(inner, Size(100, 20)));
    auto outer = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{inner}))).get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(outer, Size(100, 100)));
    REQUIRE(document.get(outer).m_children.size() == 3);
    auto get_inner = [&] (std::size_t index) {
      return document.get(
        document.get(outer).m_children[index]).m_children.front();
    };
    auto require_grids = [&] (const RepeatGrid& grid) {
      for(auto i = std::size_t(0); i != 3; ++i) {
        REQUIRE(get_grid(document, get_inner(i)) == grid);
        auto& cells = document.get(get_inner(i)).m_children;
        REQUIRE(cells.size() == static_cast<std::size_t>(
          grid.m_column_count * grid.m_row_count));
        auto origin = get_offset(document, cells.front());
        for(auto j = std::size_t(0); j != cells.size(); ++j) {
          auto column = static_cast<int>(j) % grid.m_column_count;
          auto row = static_cast<int>(j) / grid.m_column_count;
          REQUIRE(get_offset(document, cells[j]) == Point(origin.m_x +
            column * (grid.m_cell_size.m_width + grid.m_column_spacing),
            origin.m_y +
              row * (grid.m_cell_size.m_height + grid.m_row_spacing)));
        }
      }
    };
    auto initial = RepeatGrid(Size(40, 20), 20, 20, 2, 1, Size(100, 20));
    require_grids(initial);
    auto cell = get_grid(document, outer).m_cell_size;
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      get_inner(1), Size(160, 60)));
    require_grids(RepeatGrid(Size(40, 20), 20, 20, 3, 2, Size(160, 60)));
    REQUIRE(get_grid(document, outer).m_cell_size ==
      Size(cell.m_width + 60, cell.m_height + 40));
    REQUIRE(history.undo());
    require_grids(initial);
    history.execute(std::make_unique<SetRepeatGridSpacingCommand>(
      std::vector{get_inner(2)}, Orientation::HORIZONTAL, 35));
    require_grids(RepeatGrid(Size(40, 20), 35, 20, 2, 1, Size(115, 20)));
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      get_inner(0), Size(40, 20)));
    require_grids(RepeatGrid(Size(40, 20), 35, 20, 1, 1, Size(40, 20)));
  }

  TEST_CASE("nested_cell_text_name") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto measurer = [] (const Text& text) {
      return Rect(0, 0, 12 * text.m_content->size(),
        text.m_base_style.m_font.m_size + 8);
    };
    history.set_text_measurer(measurer);
    auto letter = NodeId();
    {
      auto text = make_text(u"a");
      text.m_frame = PositionedFrame();
      text.m_base_style.m_font.m_size = 20;
      text.m_runs.front().m_style = text.m_base_style;
      auto transaction = Transaction(document);
      letter = transaction.append(board.m_artboard,
        make_header("a", make_translation(10, 100)), text);
      transaction.commit();
    }
    auto inner = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{letter}, measurer))).
        get_grid();
    auto outer = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(
        std::vector{inner, board.m_rectangle}, measurer))).get_grid();
    auto cell = get_grid(document, outer).m_cell_size;
    history.execute(std::make_unique<ResizeRepeatGridCommand>(
      outer, Size(cell.m_width, 2 * cell.m_height + 20)));
    REQUIRE(document.get(outer).m_children.size() == 2);
    auto get_letter = [&] (std::size_t index) {
      for(auto& child :
          document.get(document.get(outer).m_children[index]).m_children) {
        if(is_repeat_grid(document, child)) {
          return document.get(document.get(child).m_children.front()).
            m_children.front();
        }
      }
      return NodeId();
    };
    auto edited = get_letter(1);
    auto copy = get_letter(0);
    {
      auto transaction = Transaction(document);
      auto header = document.get(edited).m_header;
      header.m_name = "Label";
      header.m_has_custom_name = true;
      transaction.replace_header(std::move(header));
      header = document.get(copy).m_header;
      header.m_has_custom_name = false;
      transaction.replace_header(std::move(header));
      transaction.commit();
    }
    history.execute(std::make_unique<EditTextCommand>(edited,
      replace_text(*document.get(edited).get_text(), TextRange(0, 1), u"C")));
    REQUIRE(*document.get(copy).get_text()->m_content == u"C");
    REQUIRE(!document.get(copy).m_header.m_has_custom_name);
    REQUIRE(document.get(copy).m_header.m_name == "C");
    REQUIRE(document.get(edited).m_header.m_name == "Label");
  }

  TEST_CASE("layout_of_cell") {
    auto document = Document();
    auto board = build_board(document);
    {
      auto transaction = Transaction(document);
      transaction.append(board.m_group,
        make_header("Dot", make_translation(10, 10)),
        make_rectangle_shape(6, 6));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(
        std::vector{board.m_group}))).get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(130, 30)));
    auto require_layouts = [&] (bool has_padding, bool has_stack) {
      REQUIRE(document.get(grid).m_children.size() == 3);
      auto& first =
        *document.get(document.get(grid).m_children[0]).get_group();
      for(auto& cell : document.get(grid).m_children) {
        auto& group = *document.get(cell).get_group();
        REQUIRE(static_cast<bool>(group.m_padding) == has_padding);
        REQUIRE(static_cast<bool>(group.m_stack) == has_stack);
        REQUIRE(group.m_padding == first.m_padding);
      }
    };
    auto cell = document.get(grid).m_children[1];
    require_layouts(false, false);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{cell}, true, estimate_text_bounds));
    require_layouts(true, false);
    history.execute(std::make_unique<SetPaddingCommand>(
      std::vector{cell}, false, estimate_text_bounds));
    require_layouts(false, false);
    history.execute(std::make_unique<SetStackCommand>(
      std::vector{cell}, Orientation::HORIZONTAL, estimate_text_bounds));
    require_layouts(false, true);
    history.undo();
    require_layouts(false, false);
    history.undo();
    require_layouts(true, false);
    history.undo();
    require_layouts(false, false);
  }

  TEST_CASE("edits_within_group_as_background_of_cell") {
    for(auto variant : {0, 1, 2, 3, 4, 5}) {
      auto index = variant % 2;
      auto operation = variant / 2;
      CAPTURE(index);
      CAPTURE(operation);
      auto document = Document();
      auto board = build_board(document);
      auto card = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(
          board.m_artboard, make_header("Card"), Group());
        auto back =
          transaction.append(card, make_header("Back"), Group());
        transaction.append(
          back, make_header("Plate"), make_rectangle_shape(80, 40));
        transaction.append(back, make_header("Mark", make_translation(0, 40)),
          make_rectangle_shape(20, 20));
        transaction.append(card, make_header("Dot", make_translation(30, 20)),
          make_rectangle_shape(10, 10));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{card}))).get_grid();
      history.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, Size(260, 60)));
      auto cells = document.get(grid).m_children;
      REQUIRE(cells.size() == 3);
      history.execute(std::make_unique<SetPaddingCommand>(
        std::vector{cells[index]}, true, estimate_text_bounds));
      auto measure = [&] (const NodeId& id) {
        return *get_bounds(document, id, get_transform(document, id));
      };
      auto require_layers = [&] (int count) {
        auto layers = document.get(
          document.get(cells.front()).m_children.front()).m_children;
        REQUIRE(layers.size() == count);
        for(auto& cell : cells) {
          auto back = document.get(cell).m_children.front();
          require_near(measure(back), Rect(0, 0, 80, 60));
          auto& children = document.get(back).m_children;
          REQUIRE(children.size() == count);
          for(auto i = 0; i != count; ++i) {
            require_near(measure(children[i]), measure(layers[i]));
          }
        }
      };
      require_layers(2);
      auto back = document.get(cells[index]).m_children.front();
      auto mark = document.get(back).m_children[1];
      if(operation == 0) {
        history.execute(std::make_unique<DeleteCommand>(std::vector{mark}));
      } else if(operation == 1) {
        history.execute(std::make_unique<TranslateCommand>(
          std::vector{mark}, Point(10, 30)));
      } else {
        history.execute(std::make_unique<InsertNodeCommand>("Rectangle", back,
          make_header("Pin", make_translation(90, 10)),
          make_rectangle_shape(30, 15)));
      }
      require_layers(operation + 1);
      history.undo();
      require_layers(2);
    }
  }

  TEST_CASE("measurer") {
    auto document = Document();
    auto board = build_board(document);
    auto history = History(document);
    auto measurer = [] (const Text&) { return Rect(0, 0, 60, 25); };
    history.set_text_measurer(measurer);
    auto command = history.execute(std::make_unique<RepeatGridCommand>(
      std::vector{board.m_rectangle, board.m_text}, measurer));
    auto grid = static_cast<const RepeatGridCommand&>(*command).get_grid();
    REQUIRE(get_grid(document, grid).m_cell_size == Size(60, 45));
  }

  TEST_CASE("arranged_layers_within_background_of_cell_in_nested_grid") {
    for(auto variant = 0; variant != 24; ++variant) {
      auto arrangement = static_cast<Arrangement>(variant % 4);
      auto outer_index = variant / 4 % 2;
      auto inner_index = variant / 8;
      CAPTURE(variant);
      auto document = Document();
      auto board = build_board(document);
      auto card = NodeId();
      {
        auto transaction = Transaction(document);
        card = transaction.append(
          board.m_artboard, make_header("Card"), Group());
        auto back =
          transaction.append(card, make_header("Back"), Group());
        transaction.append(
          back, make_header("Plate"), make_rectangle_shape(80, 40));
        transaction.append(back, make_header("Mark", make_translation(0, 40)),
          make_rectangle_shape(20, 20));
        transaction.append(back, make_header("Pin", make_translation(50, 30)),
          make_rectangle_shape(15, 30));
        transaction.append(card, make_header("Dot", make_translation(30, 20)),
          make_rectangle_shape(10, 10));
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto inner = static_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{card}))).get_grid();
      history.execute(
        std::make_unique<ResizeRepeatGridCommand>(inner, Size(260, 60)));
      history.execute(std::make_unique<SetPaddingCommand>(
        std::vector{document.get(inner).m_children.front()}, true,
        estimate_text_bounds));
      auto outer = static_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{inner}))).get_grid();
      history.execute(
        std::make_unique<ResizeRepeatGridCommand>(outer, Size(260, 140)));
      auto backgrounds = std::vector<std::vector<NodeId>>();
      auto add_backgrounds = [&] (this auto& self, const NodeId& id) -> void {
        auto& node = document.get(id);
        if(node.m_header.m_name == "Back") {
          backgrounds.back().push_back(id);
          return;
        }
        for(auto& child : node.m_children) {
          self(child);
        }
      };
      for(auto& cell : document.get(outer).m_children) {
        backgrounds.emplace_back();
        add_backgrounds(cell);
        REQUIRE(backgrounds.back().size() == 3);
      }
      REQUIRE(backgrounds.size() == 2);
      auto get_names = [&] (const NodeId& background) {
        auto names = std::vector<std::string>();
        for(auto& layer : document.get(background).m_children) {
          names.push_back(document.get(layer).m_header.m_name);
        }
        return names;
      };
      auto require_layers = [&] (const std::vector<std::string>& names) {
        for(auto& background : backgrounds | std::views::join) {
          REQUIRE(get_names(background) == names);
          for(auto& layer : document.get(background).m_children) {
            auto bounds =
              *get_bounds(document, layer, get_transform(document, layer));
            auto& name = document.get(layer).m_header.m_name;
            require_near(bounds, name == "Plate" ? Rect(0, 0, 80, 40) :
              name == "Mark" ? Rect(0, 40, 20, 20) : Rect(50, 30, 15, 30));
          }
        }
      };
      auto names = std::vector<std::string>{"Plate", "Mark", "Pin"};
      require_layers(names);
      auto edited = backgrounds[outer_index][inner_index];
      auto mark = document.get(edited).m_children[1];
      history.execute(
        std::make_unique<ArrangeCommand>(std::vector{mark}, arrangement));
      auto arranged = get_names(edited);
      REQUIRE(arranged != names);
      require_layers(arranged);
      history.undo();
      require_layers(names);
      history.redo();
      require_layers(arranged);
    }
  }
}
