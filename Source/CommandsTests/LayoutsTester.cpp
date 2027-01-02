#include <cmath>
#include <numbers>
#include <ranges>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/AlignCommands.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/HeaderCommands.hpp"
#include "Rellu/Commands/History.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  struct StackScene {
    NodeId m_stack;
    NodeId m_background;
    NodeId m_a;
    NodeId m_b;
    NodeId m_c;
  };

  struct GridScene {
    NodeId m_grid;
    std::vector<NodeId> m_cells;
    std::vector<NodeId> m_rectangles;
    std::vector<NodeId> m_texts;
  };

  StackScene build_stack(Document& document, Orientation orientation,
      bool has_background = false) {
    auto scene = StackScene();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(orientation);
    if(has_background) {
      group.m_stack->m_padding = Margins(10, 10, 10, 10);
      group.m_stack->m_has_background = true;
    }
    scene.m_stack = transaction.append(
      NodeId(), make_header("Stack", make_translation(100, 100)), group);
    auto is_vertical = orientation == Orientation::VERTICAL;
    if(has_background) {
      scene.m_background = transaction.append(scene.m_stack,
        make_header("Background", make_translation(-10, -10)),
        make_rectangle_shape(120, 130));
    }
    auto place = [&] (std::string name, double offset, double extent) {
      auto transform = is_vertical ? make_translation(0, offset) :
        make_translation(offset, 0);
      auto shape = is_vertical ? make_rectangle_shape(100, extent) :
        make_rectangle_shape(extent, 10);
      return transaction.append(
        scene.m_stack, make_header(std::move(name), transform), shape);
    };
    scene.m_a = place("A", 90, 20);
    scene.m_b = place("B", 50, 30);
    scene.m_c = place("C", 0, 40);
    auto payload = *document.get(scene.m_stack).get_group();
    payload.m_stack->m_spacing.emplace(scene.m_c, 10);
    payload.m_stack->m_spacing.emplace(scene.m_b, 10);
    transaction.replace_payload(scene.m_stack, payload);
    transaction.commit();
    document.clear_history();
    return scene;
  }

  class AutoNameCommand : public Command {
    public:
      AutoNameCommand(const NodeId& id, std::string name)
        : m_id(id),
          m_name(std::move(name)) {}

      std::string get_label() const override {
        return "Rename";
      }

      void apply(const Document& document, Transaction& transaction) override {
        auto header = document.get(m_id).m_header;
        header.m_name = m_name;
        header.m_has_custom_name = false;
        transaction.replace_header(std::move(header));
      }

    private:
      NodeId m_id;
      std::string m_name;
  };

  class InsertStackCommand : public Command {
    public:
      std::string get_label() const override {
        return "Insert Stack";
      }

      void apply(const Document& document, Transaction& transaction) override {
        auto group = Group();
        group.m_stack = Stack(Orientation::VERTICAL);
        m_stack = transaction.append(NodeId(), make_header("Stack"), group);
        auto kept = make_header("Kept");
        kept.m_stack_margin = 4;
        m_kept = transaction.append(m_stack, kept,
          make_rectangle_shape(10, 10));
        auto taken = make_header("Taken", make_translation(0, 20));
        taken.m_stack_margin = 6;
        m_taken = transaction.append(m_stack, taken,
          make_rectangle_shape(10, 10));
        auto last = make_header("Last", make_translation(0, 40));
        last.m_stack_margin = 8;
        m_last = transaction.append(m_stack, last,
          make_rectangle_shape(10, 10));
        auto payload = *document.get(m_stack).get_group();
        payload.m_stack->m_spacing.emplace(m_last, 2);
        transaction.replace_payload(m_stack, payload);
      }

      NodeId m_stack;
      NodeId m_kept;
      NodeId m_taken;
      NodeId m_last;
  };

  Text make_cell_text(const std::u16string& content) {
    auto text = make_text(content);
    text.m_frame = AreaFrame(Size(40, 20));
    return text;
  }

  GridScene build_grid(Document& document) {
    auto scene = GridScene();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_repeat_grid =
      RepeatGrid(Size(40, 40), 20, 10, 1, 3, Size(40, 140));
    scene.m_grid = transaction.append(
      NodeId(), make_header("Grid", make_translation(100, 100)), group);
    auto contents = std::vector<std::u16string>({u"One", u"Two", u"Three"});
    for(auto i = 0; i != 3; ++i) {
      auto cell = transaction.append(scene.m_grid,
        make_header("", make_translation(0, 50 * i)), Group());
      scene.m_cells.push_back(cell);
      scene.m_rectangles.push_back(transaction.append(
        cell, make_header("Rectangle"), make_rectangle_shape(40, 20)));
      scene.m_texts.push_back(transaction.append(cell,
        make_header("Text", make_translation(0, 20)),
        make_cell_text(contents[i])));
    }
    transaction.commit();
    document.clear_history();
    return scene;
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

  std::u16string get_content(const Document& document, const NodeId& id) {
    return *document.get(id).get_text()->m_content;
  }
}

TEST_SUITE("Layouts") {
  TEST_CASE("cell_counts") {
    REQUIRE(count_repeat_cells(171, 40, 0) == 5);
    REQUIRE(count_repeat_cells(28, 27, 0) == 2);
    REQUIRE(count_repeat_cells(242, 7, 18) == 10);
    REQUIRE(count_repeat_cells(80, 40, 0) == 2);
    REQUIRE(count_repeat_cells(10, 0, 0) == 1);
    REQUIRE(get_repeat_extent(3, 40, 10) == 140);
  }

  TEST_CASE("cell_limits") {
    auto limit = [] (int columns, int rows, int old_rows) {
      return limit_repeat_cells(RepeatCounts(columns, rows), old_rows);
    };
    REQUIRE(limit(200, 100, 1) == RepeatCounts(200, 100));
    REQUIRE(limit(801, 1, 1) == RepeatCounts(800, 1));
    REQUIRE(limit(1, 100000, 1) == RepeatCounts(1, 800));
    REQUIRE(limit(201, 100, 100) == RepeatCounts(200, 100));
    REQUIRE(limit(200, 101, 100) == RepeatCounts(200, 100));
    REQUIRE(limit(300, 120, 90) == RepeatCounts(222, 90));
    REQUIRE(limit(300, 120, 200) == RepeatCounts(166, 120));
    REQUIRE(limit(100000, 100000, 1) == RepeatCounts(800, 25));
    REQUIRE(limit(0, 0, 0) == RepeatCounts(1, 1));
  }

  TEST_CASE("stack_items") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    REQUIRE(get_stack_items(document, scene.m_stack) ==
      std::vector{scene.m_c, scene.m_b, scene.m_a});
    auto& stack = *document.get(scene.m_stack).get_group()->m_stack;
    REQUIRE(get_stack_margin(document, stack, scene.m_c) == 10);
    REQUIRE(get_stack_margin(document, stack, scene.m_a) == 0);
  }

  TEST_CASE("stack_flip") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto text = NodeId();
    {
      auto transaction = Transaction(document);
      auto payload = make_text(u"Flip");
      payload.m_frame = AreaFrame(Size(60, 20));
      text = transaction.append(scene.m_stack,
        make_header("Text", make_translation(0, 140)), payload);
      transaction.commit();
      document.clear_history();
    }
    auto registry = CommandRegistry();
    add_header_commands(registry, estimate_text_bounds);
    auto history = History(document);
    auto changes = std::vector<ChangeSet>();
    auto subscription = document.subscribe([&] (const auto& change) {
      changes.push_back(change);
    });
    REQUIRE(history.execute(registry.make(
      "object.transform.flip_vertically", document, std::vector{text})));
    REQUIRE(document.get(text).get_text()->m_is_flipped_vertically);
    REQUIRE(!changes.empty());
    REQUIRE(history.undo());
    REQUIRE(!document.get(text).get_text()->m_is_flipped_vertically);
  }

  TEST_CASE("stack_resize") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto history = History(document);
    history.execute(
      make_bounds_command(document, scene.m_b, Rect(0, 0, 100, 60)));
    require_frame(document, scene.m_c, Rect(0, 0, 100, 40));
    require_frame(document, scene.m_b, Rect(0, 50, 100, 60));
    require_frame(document, scene.m_a, Rect(0, 120, 100, 20));
    REQUIRE(history.get_undo_count() == 1);
    history.undo();
    require_frame(document, scene.m_a, Rect(0, 90, 100, 20));
    history.execute(
      make_bounds_command(document, scene.m_c, Rect(0, 0, 100, 5)));
    require_frame(document, scene.m_b, Rect(0, 15, 100, 30));
    require_frame(document, scene.m_a, Rect(0, 55, 100, 20));
  }

  TEST_CASE("nested_stack_resize") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto outer = NodeId();
    auto end = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_stack = Stack(Orientation::VERTICAL);
      outer = transaction.append(
        NodeId(), make_header("Outer", make_translation(100, 100)), group);
      end = transaction.append(outer,
        make_header("End", make_translation(0, 120)),
        make_rectangle_shape(100, 20));
      transaction.move(scene.m_stack, outer, 1);
      auto header = document.get(scene.m_stack).m_header;
      header.m_transform = Matrix();
      transaction.replace_header(header);
      auto payload = *document.get(outer).get_group();
      payload.m_stack->m_spacing.emplace(scene.m_stack, 10);
      transaction.replace_payload(outer, payload);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(
      make_bounds_command(document, scene.m_b, Rect(0, 0, 100, 60)));
    require_frame(document, scene.m_a, Rect(0, 120, 100, 20));
    require_frame(document, end, Rect(0, 150, 100, 20));
    history.execute(
      make_bounds_command(document, scene.m_c, Rect(0, 0, 100, 5)));
    require_frame(document, scene.m_a, Rect(0, 85, 100, 20));
    require_frame(document, end, Rect(0, 115, 100, 20));
    history.undo();
    require_frame(document, end, Rect(0, 150, 100, 20));
    history.execute(
      make_bounds_command(document, scene.m_a, Rect(0, 0, 100, 50)));
    require_frame(document, end, Rect(0, 180, 100, 20));
  }

  TEST_CASE("stack_removal") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto history = History(document);
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{scene.m_b}));
    require_frame(document, scene.m_a, Rect(0, 50, 100, 20));
    history.undo();
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{scene.m_c}));
    require_frame(document, scene.m_b, Rect(0, 0, 100, 30));
    require_frame(document, scene.m_a, Rect(0, 40, 100, 20));
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{scene.m_a}));
    auto& stack = *document.get(scene.m_stack).get_group()->m_stack;
    REQUIRE(stack.m_spacing.empty());
    require_frame(document, scene.m_b, Rect(0, 0, 100, 30));
  }

  TEST_CASE("stack_insertion") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto history = History(document);
    auto command = history.execute(std::make_unique<InsertNodeCommand>(
      "Rectangle", scene.m_stack, make_header("D", make_translation(5, 300)),
      make_rectangle_shape(100, 15)));
    auto d = static_cast<const InsertNodeCommand&>(*command).get_node();
    require_frame(document, d, Rect(5, 0, 100, 15));
    require_frame(document, scene.m_c, Rect(0, 25, 100, 40));
    require_frame(document, scene.m_b, Rect(0, 75, 100, 30));
    require_frame(document, scene.m_a, Rect(0, 115, 100, 20));
    auto& stack = *document.get(scene.m_stack).get_group()->m_stack;
    REQUIRE(stack.m_spacing.at(d) == 10);
    REQUIRE(!stack.m_spacing.contains(scene.m_a));
  }

  TEST_CASE("stack_background_arrangement") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    auto history = History(document);
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{scene.m_c}, Arrangement::SEND_TO_BACK));
    auto& children = document.get(scene.m_stack).m_children;
    REQUIRE(children.front() == scene.m_background);
    REQUIRE(children[1] == scene.m_c);
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{scene.m_c}, Arrangement::SEND_BACKWARD));
    REQUIRE(document.get(scene.m_stack).m_children.front() ==
      scene.m_background);
  }

  TEST_CASE("stack_background_reparent") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    auto outside = NodeId();
    {
      auto transaction = Transaction(document);
      outside = transaction.append(NodeId(),
        make_header("Outside", make_translation(0, 400)),
        make_rectangle_shape(100, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{outside}, scene.m_stack, 0));
    auto& children = document.get(scene.m_stack).m_children;
    REQUIRE(children.size() == 5);
    REQUIRE(children.front() == scene.m_background);
    REQUIRE(children[1] == outside);
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{scene.m_c}, scene.m_stack, 0));
    REQUIRE(document.get(scene.m_stack).m_children.front() ==
      scene.m_background);
  }

  TEST_CASE("stack_background_ungroup") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    auto history = History(document);
    auto command = history.execute(std::make_unique<GroupCommand>(
      std::vector{scene.m_background}));
    auto group = static_cast<const GroupCommand&>(*command).get_group();
    REQUIRE(document.get(scene.m_stack).m_children.front() == group);
    REQUIRE(document.get(scene.m_stack).get_group()->m_stack->
      m_has_background);
    auto transform = get_world_transform(document, scene.m_background);
    history.execute(std::make_unique<UngroupCommand>(std::vector{group}));
    REQUIRE(document.get(scene.m_stack).get_group()->m_stack->
      m_has_background);
    REQUIRE(document.get(scene.m_stack).m_children.front() ==
      scene.m_background);
    REQUIRE(get_world_transform(document, scene.m_background) == transform);
  }

  TEST_CASE("stack_item_ungroup") {
    for(auto is_overlapping : {false, true}) {
      CAPTURE(is_overlapping);
      auto document = Document();
      auto stack = NodeId();
      auto group = NodeId();
      auto upper = NodeId();
      auto lower = NodeId();
      auto next = NodeId();
      {
        auto transaction = Transaction(document);
        auto payload = Group();
        payload.m_stack = Stack();
        stack = transaction.append(NodeId(), make_header("Stack"), payload);
        next = transaction.append(stack,
          make_header("Next", make_translation(0, 60)),
          make_rectangle_shape(40, 20));
        group = transaction.append(stack, make_header("Group"), Group());
        upper = transaction.append(
          group, make_header("Upper"), make_rectangle_shape(40, 20));
        auto y = 25.0;
        if(is_overlapping) {
          y = 15;
        }
        lower = transaction.append(group,
          make_header("Lower", make_translation(0, y)),
          make_rectangle_shape(40, 50 - y));
        payload.m_stack->m_spacing.emplace(group, 10);
        transaction.replace_payload(stack, payload);
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      history.execute(std::make_unique<UngroupCommand>(std::vector{group}));
      REQUIRE(document.get(stack).m_children ==
        std::vector({next, lower, upper}));
      auto& spacing = document.get(stack).get_group()->m_stack->m_spacing;
      REQUIRE(spacing.size() == 2);
      REQUIRE(spacing.at(lower) == 10);
      REQUIRE(get_transform(document, upper) == Matrix());
      if(is_overlapping) {
        REQUIRE(spacing.at(upper) == 10);
        REQUIRE(get_transform(document, lower) == make_translation(0, 30));
        REQUIRE(get_transform(document, next) == make_translation(0, 75));
      } else {
        REQUIRE(spacing.at(upper) == 5);
        REQUIRE(get_transform(document, lower) == make_translation(0, 25));
        REQUIRE(get_transform(document, next) == make_translation(0, 60));
      }
    }
  }

  TEST_CASE("stack_background_removal") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    auto transaction = Transaction(document);
    auto payload = *document.get(scene.m_stack).get_group();
    payload.m_stack->m_padding.m_right = -5;
    transaction.replace_payload(scene.m_stack, payload);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(std::make_unique<DeleteCommand>(
      std::vector{scene.m_background}));
    auto deleted = *document.get(scene.m_stack).get_group()->m_stack;
    REQUIRE(!deleted.m_has_background);
    REQUIRE(deleted.m_padding == Margins(10, 0, 10, 10));
    REQUIRE(get_transform(document, scene.m_a) == make_translation(0, 90));
    REQUIRE(get_transform(document, scene.m_b) == make_translation(0, 50));
    history.undo();
    REQUIRE(document.get(scene.m_stack).get_group()->m_stack->
      m_has_background);
    history.execute(std::make_unique<GroupCommand>(
      std::vector{scene.m_background, scene.m_c}));
    auto grouped = *document.get(scene.m_stack).get_group()->m_stack;
    REQUIRE(!grouped.m_has_background);
    REQUIRE(grouped.m_padding == Margins());
    require_frame(document, scene.m_a, Rect(0, 180, 100, 20));
  }

  TEST_CASE("stack_margin_reorder") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    {
      auto transaction = Transaction(document);
      auto payload = *document.get(scene.m_stack).get_group();
      payload.m_stack->m_spacing[scene.m_c] = 5;
      payload.m_stack->m_spacing[scene.m_b] = 20;
      transaction.replace_payload(scene.m_stack, payload);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{scene.m_c}, Arrangement::SEND_TO_BACK));
    auto& stack = *document.get(scene.m_stack).get_group()->m_stack;
    REQUIRE(stack.m_spacing ==
      std::map<NodeId, double>{{scene.m_b, 20}, {scene.m_a, 5}});
  }

  TEST_CASE("stack_margin_arrival") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto d = NodeId();
    auto e = NodeId();
    {
      auto transaction = Transaction(document);
      auto header = make_header("D", make_translation(0, 400));
      header.m_stack_margin = 7;
      d = transaction.append(NodeId(), header, make_rectangle_shape(100, 5));
      e = transaction.append(NodeId(),
        make_header("E", make_translation(0, 500)),
        make_rectangle_shape(100, 5));
      transaction.commit();
      document.clear_history();
    }
    {
      auto transaction = Transaction(document);
      auto payload = *document.get(scene.m_stack).get_group();
      payload.m_stack->m_spacing[scene.m_c] = 15;
      transaction.replace_payload(scene.m_stack, payload);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(
      std::make_unique<ReparentCommand>(std::vector{d}, scene.m_stack, 1));
    history.execute(
      std::make_unique<ReparentCommand>(std::vector{e}, scene.m_stack, 3));
    REQUIRE(document.get(scene.m_stack).m_children ==
      std::vector{scene.m_a, d, scene.m_b, e, scene.m_c});
    auto& stack = *document.get(scene.m_stack).get_group()->m_stack;
    REQUIRE(stack.m_spacing.at(d) == 7);
    REQUIRE(stack.m_spacing.at(e) == 15);
    REQUIRE(!document.get(d).m_header.m_stack_margin);
  }

  TEST_CASE("stack_margin_duplicate") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    {
      auto transaction = Transaction(document);
      auto payload = *document.get(scene.m_stack).get_group();
      payload.m_stack->m_spacing[scene.m_c] = 15;
      transaction.replace_payload(scene.m_stack, payload);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(
      std::make_unique<DuplicateCommand>(std::vector{scene.m_b}));
    auto& children = document.get(scene.m_stack).m_children;
    REQUIRE(children.size() == 4);
    auto copy = children[2];
    auto& stack = *document.get(scene.m_stack).get_group()->m_stack;
    REQUIRE(stack.m_spacing.at(copy) == 10);
    REQUIRE(stack.m_spacing.at(scene.m_c) == 15);
    REQUIRE(!document.get(copy).m_header.m_stack_margin);
  }

  TEST_CASE("stack_margin_wrappers") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    {
      auto transaction = Transaction(document);
      auto payload = *document.get(scene.m_stack).get_group();
      payload.m_stack->m_spacing[scene.m_b] = 20;
      transaction.replace_payload(scene.m_stack, payload);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto command = history.execute(std::make_unique<GroupCommand>(
      std::vector{scene.m_c, scene.m_b}));
    auto group = static_cast<const GroupCommand&>(*command).get_group();
    auto& stack = *document.get(scene.m_stack).get_group()->m_stack;
    REQUIRE(stack.m_spacing.at(group) == 20);
    REQUIRE(!document.get(group).m_header.m_stack_margin);
    history.undo();
    auto last = history.execute(std::make_unique<GroupCommand>(
      std::vector{scene.m_b, scene.m_a}));
    auto bottom = static_cast<const GroupCommand&>(*last).get_group();
    REQUIRE(!get_item_margin(document, bottom));
    REQUIRE(get_item_margin(document, scene.m_c) == 10);
  }

  TEST_CASE("new_stack_margins") {
    auto document = Document();
    auto history = History(document);
    auto command = history.execute(std::make_unique<InsertStackCommand>());
    auto& inserted = static_cast<const InsertStackCommand&>(*command);
    auto& stack = *document.get(inserted.m_stack).get_group()->m_stack;
    for(auto& id : {inserted.m_kept, inserted.m_taken, inserted.m_last}) {
      REQUIRE(!document.get(id).m_header.m_stack_margin);
    }
    REQUIRE(stack.m_spacing.at(inserted.m_last) == 2);
    REQUIRE(stack.m_spacing.at(inserted.m_taken) == 6);
    REQUIRE(!stack.m_spacing.contains(inserted.m_kept));
  }

  TEST_CASE("last_stack_margin") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    {
      auto transaction = Transaction(document);
      auto payload = *document.get(scene.m_stack).get_group();
      payload.m_stack->m_spacing[scene.m_a] = 7;
      transaction.replace_payload(scene.m_stack, payload);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(make_bounds_command(
      document, scene.m_b, Rect(0, 0, 100, 35), estimate_text_bounds));
    auto spacing = [&] {
      return document.get(scene.m_stack).get_group()->m_stack->m_spacing;
    };
    REQUIRE(spacing().at(scene.m_a) == 7);
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{scene.m_b}, Arrangement::SEND_TO_BACK));
    REQUIRE(!spacing().contains(document.get(scene.m_stack).m_children[0]));
  }

  TEST_CASE("stack_margin_clearing") {
    auto document = Document();
    auto group = NodeId();
    auto child = NodeId();
    auto other = NodeId();
    {
      auto transaction = Transaction(document);
      auto header = make_header("Group");
      header.m_stack_margin = 4;
      group = transaction.append(NodeId(), header, Group());
      auto child_header = make_header("Child");
      child_header.m_stack_margin = 3;
      child = transaction.append(
        group, child_header, make_rectangle_shape(10, 10));
      transaction.append(
        group, make_header("Sibling"), make_rectangle_shape(10, 10));
      other = transaction.append(NodeId(), make_header("Other"), Group());
      transaction.append(
        other, make_header("Inner"), make_rectangle_shape(10, 10));
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(
      std::make_unique<ReparentCommand>(std::vector{group}, other, 0));
    REQUIRE(!document.get(group).m_header.m_stack_margin);
    REQUIRE(!document.get(child).m_header.m_stack_margin);
    history.undo();
    REQUIRE(document.get(group).m_header.m_stack_margin == 4);
    REQUIRE(document.get(child).m_header.m_stack_margin == 3);
  }

  TEST_CASE("stack_hidden_item") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto history = History(document);
    history.execute(
      std::make_unique<SetVisibilityCommand>(std::vector{scene.m_b}, false));
    require_frame(document, scene.m_a, Rect(0, 50, 100, 20));
    require_frame(document, scene.m_b, Rect(0, 50, 100, 30));
  }

  TEST_CASE("hidden_stack") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    auto history = History(document);
    auto require_places = [&] {
      require_frame(document, scene.m_b, Rect(0, 50, 100, 30));
      require_frame(document, scene.m_a, Rect(0, 90, 100, 20));
      require_frame(
        document, scene.m_background, Rect(-10, -10, 120, 130));
    };
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{scene.m_stack}, false));
    history.execute(std::make_unique<TransformCommand>(
      std::vector{scene.m_c}, make_translation(0, -100) * make_scale(1, 2),
      "Resize", TransformMode::DRAG, ResizeRule::RESPONSIVE,
      estimate_text_bounds));
    require_frame(document, scene.m_c, Rect(0, 0, 100, 80));
    require_places();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{scene.m_c}, Point(0, 200)));
    require_frame(document, scene.m_c, Rect(0, 200, 100, 80));
    REQUIRE(document.get(scene.m_stack).m_children ==
      std::vector{scene.m_background, scene.m_a, scene.m_b, scene.m_c});
    require_places();
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{scene.m_c}));
    require_places();
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{scene.m_stack}, true));
    require_places();
    while(history.undo()) {}
    require_frame(document, scene.m_c, Rect(0, 0, 100, 40));
    require_places();
  }

  TEST_CASE("stack_reorder") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto history = History(document);
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{scene.m_c}, Point(0, 70)));
    REQUIRE(document.get(scene.m_stack).m_children ==
      std::vector{scene.m_a, scene.m_c, scene.m_b});
    require_frame(document, scene.m_b, Rect(0, 0, 100, 30));
    require_frame(document, scene.m_c, Rect(0, 40, 100, 40));
    require_frame(document, scene.m_a, Rect(0, 90, 100, 20));
    history.undo();
    REQUIRE(document.get(scene.m_stack).m_children ==
      std::vector{scene.m_a, scene.m_b, scene.m_c});
    require_frame(document, scene.m_c, Rect(0, 0, 100, 40));
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{scene.m_b}, Point(25, 3)));
    require_frame(document, scene.m_b, Rect(25, 50, 100, 30));
  }

  TEST_CASE("copied_stack") {
    for(auto has_background : {false, true}) {
      CAPTURE(has_background);
      auto document = Document();
      auto scene =
        build_stack(document, Orientation::VERTICAL, has_background);
      auto outer = NodeId();
      auto last = NodeId();
      {
        auto transaction = Transaction(document);
        auto group = Group();
        group.m_stack = Stack(Orientation::VERTICAL);
        outer = transaction.append(
          NodeId(), make_header("Outer", make_translation(0, 0)), group);
        last = transaction.append(outer,
          make_header("Last", make_translation(0, 300)),
          make_rectangle_shape(100, 20));
        transaction.move(scene.m_stack, outer, 1);
        auto header = document.get(scene.m_a).m_header;
        header.m_transform = make_translation(0, 84);
        transaction.replace_header(header);
        auto payload = *document.get(scene.m_stack).get_group();
        payload.m_stack->m_spacing.emplace(scene.m_a, 7);
        transaction.replace_payload(scene.m_stack, payload);
        transaction.commit();
        document.clear_history();
      }
      auto before = get_local_bounds(document, scene.m_stack);
      auto history = History(document);
      REQUIRE(history.execute(std::make_unique<DuplicateCommand>(
        std::vector{scene.m_stack})));
      auto& children = document.get_children(outer);
      REQUIRE(children.size() == 3);
      REQUIRE(children[0] == last);
      auto copy = children[1] == scene.m_stack ? children[2] : children[1];
      auto& items = document.get_children(scene.m_stack);
      auto& copies = document.get_children(copy);
      REQUIRE(copies.size() == items.size());
      for(auto i = std::size_t(0); i != items.size(); ++i) {
        REQUIRE(document.get(copies[i]).m_header.m_transform ==
          document.get(items[i]).m_header.m_transform);
      }
      REQUIRE(get_local_bounds(document, copy) == before);
      auto& spacing = document.get(copy).get_group()->m_stack->m_spacing;
      auto& kept =
        document.get(scene.m_stack).get_group()->m_stack->m_spacing;
      REQUIRE(spacing.size() == 3);
      for(auto i = std::size_t(0); i != items.size(); ++i) {
        auto margin = kept.find(items[i]);
        auto copied = spacing.find(copies[i]);
        REQUIRE((margin == kept.end()) == (copied == spacing.end()));
        REQUIRE((margin == kept.end() || margin->second == copied->second));
      }
      auto tops = std::vector<double>();
      for(auto& id : {scene.m_stack, copy}) {
        tops.push_back(get_bounds(document, id,
          document.get(id).m_header.m_transform)->get_top());
      }
      REQUIRE(std::abs(tops[0] - tops[1]) >= before->m_height);
      REQUIRE(document.get(scene.m_a).m_header.m_transform ==
        make_translation(0, 84));
    }
  }

  TEST_CASE("copied_padding") {
    auto document = Document();
    auto changes = ChangeSet();
    auto background = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_padding = Padding(Margins(1, 2, 2, 2), true, true);
      auto box = transaction.append(NodeId(), make_header("Box"), group);
      background = transaction.append(
        box, make_header("Background"), make_rectangle_shape(43, 14));
      auto content = transaction.append(box,
        make_header("Content", make_translation(2, 0)),
        make_rectangle_shape(39, 13));
      transaction.commit();
      document.clear_history();
      changes.m_inserted = std::vector{box, background, content};
      changes.m_modified.push_back(NodeChange(box, ChangeMask::ROLES));
    }
    REQUIRE(!refresh_layouts(document, changes, LayoutOptions()));
    require_frame(document, background, Rect(0, 0, 43, 14));
    changes.m_inserted.clear();
    REQUIRE(refresh_layouts(document, changes, LayoutOptions()));
    require_frame(document, background, Rect(0, -1, 43, 16));
  }

  TEST_CASE("stack_reorder_of_several") {
    auto document = Document();
    auto items = std::vector<NodeId>(6);
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    auto stack = transaction.append(NodeId(), make_header("Stack"), group);
    for(auto i = std::size_t(6); i-- != 0;) {
      items[i] = transaction.append(stack,
        make_header("Item", make_translation(0, 30.0 * i)),
        make_rectangle_shape(40, 20));
    }
    auto payload = *document.get(stack).get_group();
    for(auto i = std::size_t(0); i != 5; ++i) {
      payload.m_stack->m_spacing.emplace(items[i], 10);
    }
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto require_order = [&] (const std::vector<std::size_t>& moved,
        double offset, const std::vector<std::size_t>& order) {
      auto nodes = std::vector<NodeId>();
      for(auto i : moved) {
        nodes.push_back(items[i]);
      }
      require_undoable(history,
        std::make_unique<TranslateCommand>(nodes, Point(0, offset)));
      auto children = std::vector<NodeId>();
      for(auto i : order | std::views::reverse) {
        children.push_back(items[i]);
      }
      REQUIRE(document.get(stack).m_children == children);
      history.undo();
    };
    require_order({0, 1}, 75, {2, 0, 3, 1, 4, 5});
    require_order({5, 4}, -125, {4, 0, 5, 1, 2, 3});
    require_order({3, 2}, 115, {0, 1, 4, 5, 2, 3});
    require_order({0, 2, 4}, 200, {1, 3, 5, 0, 2, 4});
  }

  TEST_CASE("reverted_stack_move") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto history = History(document);
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{scene.m_a}, false));
    REQUIRE(history.undo());
    REQUIRE(!history.execute(std::make_unique<TranslateCommand>(
      std::vector{scene.m_b}, Point(0, 3))));
    require_frame(document, scene.m_b, Rect(0, 50, 100, 30));
    REQUIRE(history.can_redo());
    REQUIRE(history.redo());
    REQUIRE(!document.get(scene.m_a).m_header.m_is_visible);
  }

  TEST_CASE("stack_snap") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto history = History(document);
    REQUIRE(!history.execute(std::make_unique<TranslateCommand>(
      std::vector{scene.m_b}, Point(0, 4))));
    require_frame(document, scene.m_b, Rect(0, 50, 100, 30));
    REQUIRE(history.get_undo_count() == 0);
    REQUIRE(!history.can_undo());
  }

  TEST_CASE("horizontal_stack") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::HORIZONTAL);
    auto history = History(document);
    history.execute(
      make_bounds_command(document, scene.m_b, Rect(0, 0, 50, 10)));
    require_frame(document, scene.m_a, Rect(110, 0, 20, 10));
    require_frame(document, scene.m_c, Rect(0, 0, 40, 10));
  }

  TEST_CASE("merged_stack_growth") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto source = transaction.append(NodeId(),
      make_header("Source", make_translation(50, 0)),
      make_rectangle_shape(20, 10));
    auto group = Group();
    group.m_stack = Stack(Orientation::HORIZONTAL);
    auto stack = transaction.append(NodeId(), make_header("Stack"), group);
    auto last = transaction.append(stack,
      make_header("Last", make_translation(80, 0)),
      make_rectangle_shape(20, 10));
    auto reference =
      transaction.append(stack, make_header(""), Reference(source));
    auto first = transaction.append(
      stack, make_header("First"), make_rectangle_shape(40, 10));
    auto payload = *document.get(stack).get_group();
    payload.m_stack->m_spacing.emplace(first, 10);
    payload.m_stack->m_spacing.emplace(reference, 10);
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    for(auto width : {50, 60, 70}) {
      REQUIRE(history.merge(
        make_bounds_command(document, first, Rect(0, 0, width, 10))));
    }
    REQUIRE(history.get_undo_count() == 1);
    require_frame(document, reference, Rect(80, 0, 20, 10));
    require_frame(document, last, Rect(110, 0, 20, 10));
  }

  TEST_CASE("held_layout") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto history = History(document);
    history.hold_layout(std::vector{scene.m_c});
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{scene.m_c}, Point(0, 35)));
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{scene.m_c}, Point(0, 35)));
    require_frame(document, scene.m_c, Rect(0, 70, 100, 40));
    require_frame(document, scene.m_b, Rect(0, 0, 100, 30));
    require_frame(document, scene.m_a, Rect(0, 90, 100, 20));
    history.release_layout();
    history.seal();
    require_frame(document, scene.m_c, Rect(0, 40, 100, 40));
    REQUIRE(history.get_undo_count() == 1);
    history.undo();
    require_frame(document, scene.m_c, Rect(0, 0, 100, 40));
    require_frame(document, scene.m_b, Rect(0, 50, 100, 30));
    history.hold_layout(std::vector{scene.m_b});
    history.merge(std::make_unique<TranslateCommand>(
      std::vector{scene.m_b}, Point(0, 5)));
    history.release_layout();
    require_frame(document, scene.m_b, Rect(0, 50, 100, 30));
    REQUIRE(history.get_undo_count() == 0);
  }

  TEST_CASE("padding") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_padding = Padding(Margins(10, 40, 30, 20), true, true);
    auto box = transaction.append(NodeId(), make_header("Box"), group);
    auto background = transaction.append(box,
      make_header("Background", make_translation(20, 40)),
      make_rectangle_shape(160, 100));
    auto content = transaction.append(box,
      make_header("Content", make_translation(40, 50)),
      make_rectangle_shape(100, 60));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(
      make_bounds_command(document, content, Rect(0, 0, 50, 20)));
    require_frame(document, background, Rect(20, 40, 110, 60));
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{content}, Point(100, 100)));
    require_frame(document, background, Rect(120, 140, 110, 60));
    history.execute(
      make_bounds_command(document, background, Rect(0, 0, 400, 400)));
    require_frame(document, background, Rect(120, 140, 400, 400));
    REQUIRE(document.get(box).get_group()->m_padding->m_padding ==
      Margins(10, 330, 370, 20));
    REQUIRE(history.get_undo_count() == 3);
  }

  TEST_CASE("padding_background_edits") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_padding = Padding(Margins(8, 8, 0, 8), true, true);
    auto box = transaction.append(
      NodeId(), make_header("Box", make_translation(-15, 0)), group);
    auto background = transaction.append(box,
      make_header("Background", make_translation(15, 0)),
      make_rectangle_shape(50, 28));
    auto label = transaction.append(box,
      make_header("Label", make_translation(23, 8)),
      make_rectangle_shape(34, 10));
    auto hover = transaction.append(box,
      make_header("Hover", make_translation(23, 26)),
      make_rectangle_shape(34, 2));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto get_padding = [&] {
      return *document.get(box).get_group()->m_padding;
    };
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{hover}, Point(0, -13)));
    require_frame(document, background, Rect(15, 0, 50, 18));
    REQUIRE(get_padding().m_padding == Margins(8, 8, 0, 8));
    history.undo();
    history.execute(std::make_unique<AlignCommand>(
      std::vector{background, hover}, ObjectAlignment::MIDDLE,
      estimate_text_bounds));
    require_frame(document, hover, Rect(23, 13, 34, 2));
    require_frame(document, background, Rect(15, 0, 50, 28));
    REQUIRE(get_padding().m_padding == Margins(8, 8, 10, 8));
    REQUIRE(get_padding().m_has_background);
    history.undo();
    history.execute(
      make_bounds_command(document, background, Rect(0, 0, 50, 21)));
    require_frame(document, background, Rect(15, 0, 50, 21));
    require_frame(document, label, Rect(23, 8, 34, 10));
    REQUIRE(!get_padding().m_has_background);
    REQUIRE(get_padding().m_padding == Margins());
    history.undo();
    history.execute(std::make_unique<TransformCommand>(
      std::vector{background}, make_rotation(std::numbers::pi / 8,
        Point(25, 14)), "Rotate", TransformMode::DRAG,
      ResizeRule::RESPONSIVE, estimate_text_bounds));
    auto cosine = std::cos(std::numbers::pi / 8);
    auto sine = std::sin(std::numbers::pi / 8);
    auto width = 50 * cosine + 28 * sine;
    auto height = 50 * sine + 28 * cosine;
    auto padding = get_padding().m_padding;
    REQUIRE(padding.m_left == doctest::Approx(width / 2 - 17));
    REQUIRE(padding.m_right == doctest::Approx(width / 2 - 17));
    REQUIRE(padding.m_top == doctest::Approx(height / 2 - 6));
    REQUIRE(padding.m_bottom == doctest::Approx(height / 2 - 14));
    REQUIRE(get_padding().m_has_background);
  }

  TEST_CASE("stack_background") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    auto history = History(document);
    history.execute(
      make_bounds_command(document, scene.m_b, Rect(0, 0, 100, 60)));
    require_frame(document, scene.m_background, Rect(-10, -10, 120, 160));
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{scene.m_c}));
    require_frame(document, scene.m_b, Rect(0, 0, 100, 60));
    require_frame(document, scene.m_background, Rect(-10, -10, 120, 110));
  }

  TEST_CASE("stack_background_path") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    auto history = History(document);
    auto frame = Rect(-10, -10, 120, 130);
    for(auto apex : {0, 20, 40}) {
      CAPTURE(apex);
      auto path = Path();
      path.move_to(Point(apex, 0));
      path.line_to(Point(60, 60));
      path.line_to(Point(0, 60));
      path.close();
      history.execute(std::make_unique<SetPathCommand>("Edit",
        scene.m_background, PathShape(Shared(path))));
      require_frame(document, scene.m_background, frame);
      auto& geometry = std::get<PathShape>(
        document.get(scene.m_background).get_shape()->m_geometry);
      auto point = document.get(scene.m_background).m_header.m_transform.map(
        geometry.m_path->get_segments().front().m_points.front());
      REQUIRE(point.m_x == doctest::Approx(-10 + 2 * apex));
    }
    auto shape = *document.get(scene.m_background).get_shape();
    history.execute(make_bounds_command(
      document, scene.m_background, Rect(0, 0, 400, 400)));
    require_frame(document, scene.m_background, frame);
    REQUIRE(*document.get(scene.m_background).get_shape() == shape);
  }

  TEST_CASE("stack_unfit_background") {
    for(auto is_stacked : {false, true}) {
      CAPTURE(is_stacked);
      auto document = Document();
      auto scene = build_stack(document, Orientation::VERTICAL, true);
      auto transaction = Transaction(document);
      if(is_stacked) {
        auto header = document.get(scene.m_background).m_header;
        auto shape = *document.get(scene.m_background).get_shape();
        transaction.remove(scene.m_background);
        auto group = Group();
        group.m_stack = Stack();
        scene.m_background =
          transaction.insert(scene.m_stack, 0, std::move(header), group);
        transaction.append(
          scene.m_background, make_header("Rectangle"), std::move(shape));
      } else {
        auto header = document.get(scene.m_background).m_header;
        header.m_transform_3d = Transform3d();
        transaction.replace_header(std::move(header));
      }
      transaction.commit();
      document.clear_history();
      auto history = History(document);
      history.execute(
        make_bounds_command(document, scene.m_b, Rect(0, 0, 100, 60)));
      require_frame(document, scene.m_a, Rect(0, 120, 100, 20));
      auto& stack = *document.get(scene.m_stack).get_group()->m_stack;
      REQUIRE(!stack.m_has_background);
      REQUIRE(stack.m_padding == Margins());
      auto transform = get_transform(document, scene.m_background);
      REQUIRE(transform.m_a == 1);
      REQUIRE(transform.m_d == 1);
    }
  }

  TEST_CASE("padding_background_grouped_with_content") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_padding = Padding(Margins(7, 8, 0, 8), true, true);
    auto box = transaction.append(
      NodeId(), make_header("Box", make_translation(100, 100)), group);
    auto background = transaction.append(
      box, make_header("Background"), make_rectangle_shape(50, 28));
    auto marker = transaction.append(box,
      make_header("Marker", make_translation(8, 26)),
      make_rectangle_shape(34, 2));
    transaction.append(box, make_header("Label", make_translation(8, 7)),
      make_rectangle_shape(34, 14));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto wrapper = static_cast<const GroupCommand&>(*history.execute(
      std::make_unique<GroupCommand>(std::vector{background, marker})))
        .get_group();
    REQUIRE(document.get(box).m_children.front() == wrapper);
    auto& padding = *document.get(box).get_group()->m_padding;
    REQUIRE(padding.m_has_background);
    REQUIRE(padding.m_padding == Margins(7, 8, 7, 8));
    REQUIRE(get_transform(document, background) == Matrix());
    REQUIRE(get_transform(document, marker) == make_translation(8, 26));
    require_frame(document, background, Rect(0, 0, 50, 28));
  }

  TEST_CASE("padding_background_removal") {
    for(auto is_overlapping : {false, true}) {
      CAPTURE(is_overlapping);
      auto document = Document();
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_padding = Padding(Margins(10, 40, -5, 20), true, true);
      auto box = transaction.append(NodeId(), make_header("Box"), group);
      auto background = transaction.append(box,
        make_header("Background", make_translation(20, 40)),
        make_rectangle_shape(160, 100));
      auto offset = is_overlapping ? 0 : 300;
      auto next = transaction.append(box,
        make_header("Next", make_translation(30 + offset, 45)),
        make_rectangle_shape(120, 80));
      auto content = transaction.append(box,
        make_header("Content", make_translation(40, 50)),
        make_rectangle_shape(100, 60));
      transaction.commit();
      document.clear_history();
      auto history = History(document);
      history.execute(
        std::make_unique<DeleteCommand>(std::vector{background}));
      auto& padding = *document.get(box).get_group()->m_padding;
      REQUIRE(padding.m_has_background == is_overlapping);
      require_frame(document, next, Rect(30 + offset, 45, 120, 80));
      if(is_overlapping) {
        REQUIRE(padding.m_padding == Margins(5, 10, 15, 10));
      } else {
        REQUIRE(padding.m_padding == Margins(10, 40, 0, 20));
      }
      history.execute(
        make_bounds_command(document, content, Rect(0, 0, 50, 20)));
      if(is_overlapping) {
        require_frame(document, next, Rect(30, 45, 70, 40));
      } else {
        require_frame(document, next, Rect(330, 45, 120, 80));
      }
    }
  }

  TEST_CASE("padding_contents_hidden") {
    for(auto mode : {0, 1, 2}) {
      CAPTURE(mode);
      auto is_stacked = mode != 0;
      auto is_deleted = mode == 2;
      auto document = Document();
      auto transaction = Transaction(document);
      auto parent = NodeId();
      auto first = NodeId();
      if(is_stacked) {
        auto stack = Group();
        stack.m_stack = Stack(Orientation::VERTICAL);
        parent = transaction.append(
          NodeId(), make_header("Stack", make_translation(100, 100)), stack);
      }
      auto group = Group();
      group.m_padding = Padding(Margins(10, 10, 10, 10), true, true);
      auto box = transaction.append(
        parent, make_header("Box", make_translation(0, 30)), group);
      auto background = transaction.append(box,
        make_header("Background", make_translation(5, 10)),
        make_rectangle_shape(100, 40));
      auto content = transaction.append(box,
        make_header("Content", make_translation(15, 20)),
        make_rectangle_shape(80, 20));
      if(is_stacked) {
        first = transaction.append(parent,
          make_header("First", make_translation(0, 0)),
          make_rectangle_shape(100, 20));
        auto payload = *document.get(parent).get_group();
        payload.m_stack->m_spacing.emplace(first, 20);
        transaction.replace_payload(parent, payload);
      }
      transaction.commit();
      document.clear_history();
      auto history = History(document);
      if(is_deleted) {
        history.execute(
          std::make_unique<DeleteCommand>(std::vector{content}));
      } else {
        history.execute(std::make_unique<SetVisibilityCommand>(
          std::vector{content}, false));
      }
      auto& padding = *document.get(box).get_group()->m_padding;
      REQUIRE(!padding.m_has_background);
      REQUIRE(get_transform(document, background) == make_translation(5, 10));
      if(is_stacked && !is_deleted) {
        REQUIRE(get_transform(document, box) == make_translation(0, 20));
        REQUIRE(get_transform(document, first) == make_translation(0, -10));
      } else {
        REQUIRE(get_transform(document, box) == make_translation(0, 30));
      }
    }
  }

  TEST_CASE("padding_contents_hidden_in_nested_stack") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto make_stack = [&] (const NodeId& parent, std::string name,
        Orientation orientation, const Matrix& transform) {
      auto group = Group();
      group.m_stack = Stack(orientation);
      return transaction.append(
        parent, make_header(std::move(name), transform), group);
    };
    auto outer = make_stack(NodeId(), "Outer", Orientation::VERTICAL,
      make_translation(100, 100));
    auto palette = make_stack(
      outer, "Palette", Orientation::HORIZONTAL, Matrix());
    auto labels = std::vector<NodeId>();
    auto swatches = std::vector<std::vector<NodeId>>();
    for(auto column = 0; column != 2; ++column) {
      auto stack = make_stack(palette, "Column", Orientation::VERTICAL,
        make_translation(30 * column, 0));
      swatches.emplace_back();
      for(auto row = 1; row >= 0; --row) {
        auto group = Group();
        group.m_padding = Padding(Margins(2, 2, 2, 2), true, true);
        auto swatch = transaction.append(stack,
          make_header("Swatch", make_translation(0, 20 * row - 100)), group);
        transaction.append(swatch,
          make_header("Box", make_translation(0, 100)),
          make_rectangle_shape(20, 10));
        labels.push_back(transaction.append(swatch,
          make_header("Label", make_translation(2, 102)),
          make_rectangle_shape(16, 6)));
        swatches.back().push_back(swatch);
      }
      auto payload = *document.get(stack).get_group();
      payload.m_stack->m_spacing.emplace(swatches.back().back(), 10);
      transaction.replace_payload(stack, payload);
    }
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{labels[1]}, false));
    REQUIRE(get_transform(document, swatches[0][0]) ==
      make_translation(0, -180));
    REQUIRE(get_transform(document, swatches[0][1]) ==
      make_translation(0, -200));
    REQUIRE(get_transform(document, swatches[1][0]) ==
      make_translation(0, -80));
    REQUIRE(get_transform(document, swatches[1][1]) ==
      make_translation(0, -100));
    REQUIRE(get_transform(document, palette) == Matrix());
  }

  TEST_CASE("padding_child_leaves") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto stack = Group();
    stack.m_stack = Stack(Orientation::VERTICAL);
    auto parent = transaction.append(
      NodeId(), make_header("Stack", make_translation(300, 400)), stack);
    auto group = Group();
    group.m_padding = Padding(Margins(50, 50, 50, 50), true, false);
    auto box = transaction.append(
      parent, make_header("Box", make_translation(-700, -300)), group);
    auto body = transaction.append(box,
      make_header("Body", make_translation(50, 126)),
      make_rectangle_shape(100, 40));
    auto title = transaction.append(box,
      make_header("Title", make_translation(50, 52)),
      make_rectangle_shape(100, 24));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{title}, NodeId(), 0, EmptiedParents::ALL));
    REQUIRE(document.get(title).m_parent.is_nil());
    REQUIRE(get_transform(document, box) == make_translation(-700, -300));
    REQUIRE(get_transform(document, body) == make_translation(50, 126));
  }

  TEST_CASE("padding_background_text") {
    for(auto is_overlapping : {false, true}) {
      CAPTURE(is_overlapping);
      auto document = Document();
      auto box = NodeId();
      auto label = NodeId();
      {
        auto transaction = Transaction(document);
        auto group = Group();
        group.m_padding = Padding(Margins(), true, false);
        box = transaction.append(NodeId(), make_header("Box"), group);
        transaction.append(box, make_header("Body",
          make_translation(10, is_overlapping ? 5 : 40)),
          make_rectangle_shape(50, 50));
        auto text = make_text(u"Label");
        text.m_frame = AreaFrame(Size(100, 20));
        label = transaction.append(box, make_header("Label"), text);
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      history.execute(
        std::make_unique<ReparentCommand>(std::vector{label}, box, 0));
      REQUIRE(document.get(box).m_children.front() == label);
      REQUIRE(!document.get(box).get_group()->m_padding->m_has_background);
    }
  }

  TEST_CASE("background_deleted_in_stack") {
    for(auto is_stacked : {false, true}) {
      CAPTURE(is_stacked);
      auto document = Document();
      auto item = NodeId();
      auto background = NodeId();
      {
        auto transaction = Transaction(document);
        auto group = Group();
        group.m_stack = Stack(Orientation::VERTICAL);
        auto outer = transaction.append(NodeId(),
          make_header("Outer", make_translation(100, 100)), group);
        auto inner = Group();
        if(is_stacked) {
          inner.m_stack = Stack(Orientation::VERTICAL);
          inner.m_stack->m_padding = Margins(50, 50, 50, 50);
          inner.m_stack->m_has_background = true;
        } else {
          inner.m_padding = Padding(Margins(50, 50, 50, 50), true, true);
        }
        item = transaction.append(
          outer, make_header("Item", make_translation(0, 60)), inner);
        background = transaction.append(
          item, make_header("Background"), make_rectangle_shape(200, 120));
        transaction.append(item,
          make_header("Content", make_translation(50, 50)),
          make_rectangle_shape(100, 20));
        auto top = transaction.append(
          outer, make_header("Top"), make_rectangle_shape(200, 50));
        auto payload = *document.get(outer).get_group();
        payload.m_stack->m_spacing.emplace(top, 10);
        transaction.replace_payload(outer, payload);
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto transform = get_transform(document, item);
      history.execute(
        std::make_unique<DeleteCommand>(std::vector{background}));
      REQUIRE(get_transform(document, item) == transform);
      auto group = document.get(item).get_group();
      REQUIRE((is_stacked ? group->m_stack->m_padding :
        group->m_padding->m_padding) == Margins(50, 50, 50, 50));
    }
  }

  TEST_CASE("stack_padding_cross_axis") {
    auto document = Document();
    auto background = NodeId();
    auto top = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_stack = Stack(Orientation::VERTICAL);
      group.m_stack->m_has_background = true;
      auto outer = transaction.append(NodeId(),
        make_header("Outer", make_translation(100, 100)), group);
      background = transaction.append(
        outer, make_header("Background"), make_rectangle_shape(200, 50));
      auto row = Group();
      row.m_stack = Stack(Orientation::HORIZONTAL);
      row.m_stack->m_padding = Margins(0, 0, 0, 16);
      auto header = transaction.append(
        outer, make_header("Header", make_translation(11, 30)), row);
      transaction.append(
        header, make_header("Cell"), make_rectangle_shape(100, 20));
      top = transaction.append(
        outer, make_header("Top"), make_rectangle_shape(200, 20));
      auto payload = *document.get(outer).get_group();
      payload.m_stack->m_spacing.emplace(top, 10);
      transaction.replace_payload(outer, payload);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{top}, Point(0, 1), "Move"));
    require_frame(document, background, Rect(0, 0, 200, 50));
  }

  TEST_CASE("group_background") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    auto transform = get_transform(document, scene.m_background);
    auto history = History(document);
    auto group = static_cast<const GroupCommand&>(*history.execute(
      std::make_unique<GroupCommand>(
        std::vector{scene.m_background}))).get_group();
    REQUIRE(document.get(group).m_parent == scene.m_stack);
    REQUIRE(document.get(group).m_header.m_transform == Matrix());
    REQUIRE(get_transform(document, scene.m_background) == transform);
  }

  TEST_CASE("repeat_grid_stack_margins") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    {
      auto transaction = Transaction(document);
      auto payload = *document.get(scene.m_stack).get_group();
      payload.m_stack->m_spacing[scene.m_c] = 50;
      transaction.replace_payload(scene.m_stack, payload);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(
        std::vector{scene.m_background, scene.m_c}))).get_grid();
    auto cell = document.get(grid).m_children.front();
    REQUIRE(document.get(scene.m_c).m_header.m_stack_margin == 50.0);
    auto margin = get_item_margin(document, grid);
    REQUIRE(margin);
    REQUIRE(document.get(cell).m_header.m_stack_margin == margin);
  }

  TEST_CASE("repeat_grid_cell_arrival_margin") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL, true);
    auto history = History(document);
    auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(
        std::vector{scene.m_background, scene.m_b, scene.m_c}))).get_grid();
    auto cell = document.get(grid).m_children.front();
    REQUIRE(document.get(cell).m_header.m_stack_margin == 10.0);
    REQUIRE(get_item_margin(document, grid) == 10.0);
  }

  TEST_CASE("nested_repeat_grid_cell_stacks") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto history = History(document);
    auto inner = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{scene.m_b}))).get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(inner, Size(220, 30)));
    auto outer = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(
        std::vector{scene.m_stack}))).get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(outer, Size(700, 110)));
    auto stacks = document.get(outer).m_children;
    REQUIRE(stacks.size() == 3);
    auto require_stacks = [&] (const std::vector<double>& offsets,
        double height) {
      for(auto& stack : stacks) {
        auto& items = document.get(stack).m_children;
        REQUIRE(items.size() == offsets.size());
        for(auto i = std::size_t(0); i != items.size(); ++i) {
          REQUIRE(
            get_transform(document, items[i]).m_ty == doctest::Approx(
              offsets[i]));
        }
        REQUIRE(get_bounds(document, stack, Matrix())->m_height == height);
      }
    };
    require_stacks({90, 50, 0}, 110);
    auto item = document.get(stacks[1]).m_children[1];
    auto cell = document.get(item).m_children.front();
    history.execute(std::make_unique<TranslateCommand>(
      std::vector{document.get(cell).m_children.front()}, Point(0, 3),
      "Move"));
    require_stacks({90, 50, 0}, 110);
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(item, Size(220, 33)));
    require_stacks({93, 50, 0}, 113);
    REQUIRE(history.undo());
    require_stacks({90, 50, 0}, 110);
  }

  TEST_CASE("many_nested_repeat_grids") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group =
      transaction.append(NodeId(), make_header("Group"), Group());
    transaction.append(
      group, make_header("Left"), make_rectangle_shape(20, 20));
    transaction.append(group, make_header("Right", make_translation(20, 0)),
      make_rectangle_shape(20, 20));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto repeat = [&] (const NodeId& id, Size size) {
      auto grid = static_cast<const RepeatGridCommand&>(*history.execute(
        std::make_unique<RepeatGridCommand>(std::vector{id}))).get_grid();
      history.execute(
        std::make_unique<ResizeRepeatGridCommand>(grid, size));
      return grid;
    };
    auto inner = repeat(group, Size(150, 20));
    auto count = document.get(inner).m_children.size();
    auto outer = repeat(inner, Size(2000, 20));
    REQUIRE(count > 1);
    REQUIRE(document.get(outer).m_children.size() > 8);
    auto find_grid = [&] (NodeId id) {
      while(!document.get(id).get_group()->m_repeat_grid) {
        id = document.get(id).m_children.front();
      }
      return id;
    };
    auto require_width = [&] (double width) {
      for(auto& cell : document.get(outer).m_children) {
        auto grid = find_grid(cell);
        REQUIRE(document.get(grid).m_children.size() == count);
        REQUIRE(document.get(grid).get_group()->m_repeat_grid->
          m_cell_size == Size(width, 20));
      }
    };
    require_width(40);
    auto item = document.get(
      find_grid(document.get(outer).m_children[2])).m_children[1];
    while(document.get(item).get_group()) {
      item = document.get(item).m_children.back();
    }
    for(auto i = 1; i != 4; ++i) {
      history.merge(std::make_unique<TranslateCommand>(
        std::vector{item}, Point(5, 0), "Move"));
      require_width(40 + 5 * i);
    }
    REQUIRE(history.undo());
    require_width(40);
    REQUIRE(history.redo());
    require_width(55);
  }

  TEST_CASE("padding_background_gain") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_padding = Padding(Margins(), true, false);
    auto box = transaction.append(NodeId(), make_header("Box"), group);
    auto bottom = transaction.append(
      box, make_header("Bottom"), make_rectangle_shape(50, 60));
    auto top = transaction.append(box,
      make_header("Top", make_translation(100, 0)),
      make_rectangle_shape(20, 20));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto move = [&] (Point delta) {
      history.merge(std::make_unique<TranslateCommand>(
        std::vector{top}, delta, "Move"));
    };
    auto get_padding = [&] {
      return *document.get(box).get_group()->m_padding;
    };
    move(Point(-90, 5));
    REQUIRE(get_padding() == Padding(Margins(5, 20, 35, 10), true, true));
    require_frame(document, bottom, Rect(0, 0, 50, 60));
    REQUIRE(history.get_undo_count() == 1);
    history.undo();
    REQUIRE(get_padding() == *group.m_padding);
    history.hold_settling();
    move(Point(-90, 5));
    REQUIRE(get_padding() == *group.m_padding);
    move(Point(10, 0));
    REQUIRE(get_padding() == *group.m_padding);
    history.release_settling();
    REQUIRE(get_padding() == Padding(Margins(5, 10, 35, 20), true, true));
    REQUIRE(history.get_undo_count() == 1);
    history.undo();
    history.hold_settling();
    move(Point(-90, 5));
    move(Point(90, -5));
    history.release_settling();
    REQUIRE(get_padding() == *group.m_padding);
    REQUIRE(history.get_undo_count() == 0);
  }

  TEST_CASE("hidden_content_background") {
    for(auto is_stacked : {false, true}) {
      CAPTURE(is_stacked);
      auto document = Document();
      auto scene = build_stack(document, Orientation::VERTICAL, true);
      if(!is_stacked) {
        auto transaction = Transaction(document);
        auto payload = *document.get(scene.m_stack).get_group();
        payload.m_stack = std::nullopt;
        payload.m_padding = Padding(Margins(10, 10, 10, 10), true, true);
        transaction.replace_payload(scene.m_stack, payload);
        transaction.commit();
        document.clear_history();
      }
      auto history = History(document);
      auto has_background = [&] {
        auto group = document.get(scene.m_stack).get_group();
        return is_stacked ? group->m_stack->m_has_background :
          group->m_padding->m_has_background;
      };
      history.execute(std::make_unique<SetVisibilityCommand>(
        std::vector{scene.m_a, scene.m_b}, false));
      REQUIRE(has_background());
      history.execute(std::make_unique<SetVisibilityCommand>(
        std::vector{scene.m_c}, false));
      REQUIRE(!has_background());
      auto group = document.get(scene.m_stack).get_group();
      REQUIRE((is_stacked ? group->m_stack->m_padding :
        group->m_padding->m_padding) == Margins());
      history.undo();
      REQUIRE(has_background());
    }
  }

  TEST_CASE("hidden_background_in_stack_item") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::HORIZONTAL);
    auto stack = transaction.append(NodeId(), make_header("Row"), group);
    auto padded = Group();
    padded.m_padding = Padding(Margins(4, 4, 4, 4), true, true);
    auto items = std::vector<NodeId>();
    for(auto i = 3; i >= 0; --i) {
      auto item = transaction.append(
        stack, make_header("Chip", make_translation(24 * i, 0)), padded);
      auto header = make_header("Edge");
      header.m_is_visible = false;
      transaction.append(item, header, make_rectangle_shape(20, 20));
      transaction.append(item, make_header("Dot", make_translation(4, 4)),
        make_rectangle_shape(12, 12));
      items.insert(items.begin(), item);
    }
    for(auto i = std::size_t(0); i + 1 < items.size(); ++i) {
      group.m_stack->m_spacing.emplace(items[i], 4);
    }
    transaction.replace_payload(stack, group);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    REQUIRE(get_bounds(document, items[0], Matrix(), BoundsType::GEOMETRY) ==
      Rect(4, 4, 12, 12));
    REQUIRE(get_bounds(document, items[0], Matrix(), BoundsType::LAYOUT) ==
      Rect(0, 0, 20, 20));
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{items[1]}));
    REQUIRE(get_transform(document, items[0]) == Matrix());
    REQUIRE(get_transform(document, items[2]) == make_translation(24, 0));
    REQUIRE(get_transform(document, items[3]) == make_translation(48, 0));
    history.execute(make_bounds_command(document,
      document.get(items[0]).m_children.back(), Rect(0, 0, 22, 12)));
    require_frame(document, document.get(items[0]).m_children.front(),
      Rect(0, 0, 30, 20));
    REQUIRE(get_transform(document, items[2]) == make_translation(34, 0));
    REQUIRE(get_transform(document, items[3]) == make_translation(58, 0));
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    REQUIRE(get_transform(document, items[2]) == make_translation(48, 0));
    history.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{document.get(items[0]).m_children.front()}, true));
    REQUIRE(get_transform(document, items[1]) == make_translation(24, 0));
  }

  TEST_CASE("nested_stacks") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto transaction = Transaction(document);
    transaction.remove(scene.m_b);
    auto group = Group();
    group.m_stack = Stack(Orientation::HORIZONTAL);
    auto row = transaction.insert(scene.m_stack, 1,
      make_header("Row", make_translation(0, 50)), group);
    auto last = transaction.append(row,
      make_header("Last", make_translation(30, 0)),
      make_rectangle_shape(20, 30));
    auto first = transaction.append(row, make_header("First"),
      make_rectangle_shape(20, 30));
    auto inner = *document.get(row).get_group();
    inner.m_stack->m_spacing.emplace(first, 10);
    transaction.replace_payload(row, inner);
    auto outer = *document.get(scene.m_stack).get_group();
    outer.m_stack->m_spacing.emplace(row, 10);
    transaction.replace_payload(scene.m_stack, outer);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(
      make_bounds_command(document, first, Rect(0, 0, 40, 50)));
    require_frame(document, last, Rect(50, 0, 20, 30));
    require_frame(document, row, Rect(0, 50, 70, 50));
    require_frame(document, scene.m_a, Rect(0, 110, 100, 20));
    REQUIRE(history.get_undo_count() == 1);
  }

  TEST_CASE("cell_propagation") {
    auto document = Document();
    auto scene = build_grid(document);
    auto history = History(document);
    history.execute(make_bounds_command(
      document, scene.m_rectangles[1], Rect(0, 0, 60, 20)));
    for(auto& rectangle : scene.m_rectangles) {
      require_frame(document, rectangle, Rect(0, 0, 60, 20));
    }
    auto& grid = *document.get(scene.m_grid).get_group()->m_repeat_grid;
    REQUIRE(grid.m_cell_size == Size(60, 40));
    REQUIRE(grid.m_column_spacing == 0);
    REQUIRE(grid.m_row_spacing == 10);
    REQUIRE(grid.m_size == Size(40, 140));
    REQUIRE(get_transform(document, scene.m_cells[2]) ==
      make_translation(0, 100));
    REQUIRE(history.get_undo_count() == 1);
    history.undo();
    require_frame(document, scene.m_rectangles[0], Rect(0, 0, 40, 20));
    history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_rectangles[0]}, SolidFill(make_color(0, 0, 255))));
    REQUIRE(document.get(scene.m_rectangles[2]).get_shape()->m_style.m_fill ==
      Fill(SolidFill(make_color(0, 0, 255))));
  }

  TEST_CASE("merged_cell_growth") {
    auto document = Document();
    auto scene = build_grid(document);
    auto history = History(document);
    for(auto i = 0; i != 3; ++i) {
      REQUIRE(history.merge(std::make_unique<TranslateCommand>(
        std::vector{scene.m_texts[0]}, Point(5, 0), "Nudge")));
    }
    REQUIRE(history.get_undo_count() == 1);
    auto& grid = *document.get(scene.m_grid).get_group()->m_repeat_grid;
    REQUIRE(grid.m_cell_size == Size(55, 40));
    REQUIRE(grid.m_column_spacing == 5);
    REQUIRE(grid.m_size == Size(40, 140));
  }

  TEST_CASE("overlapping_cells") {
    auto document = Document();
    auto scene = build_grid(document);
    auto history = History(document);
    for(auto height : {60.0, 90.0}) {
      history.execute(make_bounds_command(
        document, scene.m_rectangles[1], Rect(0, 0, 40, height)));
      for(auto i = 0; i != 3; ++i) {
        REQUIRE(get_transform(document, scene.m_cells[i]) ==
          make_translation(0, 50 * i));
      }
      auto& grid = *document.get(scene.m_grid).get_group()->m_repeat_grid;
      REQUIRE(grid.m_cell_size == Size(40, height));
      REQUIRE(grid.m_row_spacing == 50 - height);
      REQUIRE(grid.m_size == Size(40, 140));
    }
  }

  TEST_CASE("cell_growth_before_origin") {
    auto document = Document();
    auto scene = build_grid(document);
    auto history = History(document);
    for(auto i = 1; i != 3; ++i) {
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{scene.m_rectangles[1]}, Point(-15, -10), "Move"));
      require_frame(document, scene.m_rectangles[2],
        Rect(-15 * i, -10 * i, 40, 20));
      REQUIRE(get_transform(document, scene.m_grid) ==
        make_translation(100, 100));
      for(auto j = 0; j != 3; ++j) {
        REQUIRE(get_transform(document, scene.m_cells[j]) ==
          make_translation(0, 50 * j));
      }
      auto& grid = *document.get(scene.m_grid).get_group()->m_repeat_grid;
      REQUIRE(grid.m_cell_size == Size(40 + 15 * i, 40 + 10 * i));
      REQUIRE(grid.m_row_spacing == 10 - 10 * i);
      REQUIRE(grid.m_size == Size(40, 140));
    }
  }

  TEST_CASE("largest_cell") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    transaction.append(
      scene.m_cells[1], make_header("Wide"), make_rectangle_shape(70, 10));
    auto group = *document.get(scene.m_grid).get_group();
    group.m_repeat_grid->m_cell_size = Size(70, 40);
    group.m_repeat_grid->m_column_spacing = -10;
    transaction.replace_payload(scene.m_grid, group);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(make_bounds_command(
      document, scene.m_rectangles[0], Rect(0, 0, 60, 20)));
    REQUIRE(*document.get(scene.m_grid).get_group() == group);
    history.execute(make_bounds_command(
      document, scene.m_rectangles[0], Rect(0, 0, 79.5, 20)));
    auto& grid = *document.get(scene.m_grid).get_group()->m_repeat_grid;
    REQUIRE(grid.m_cell_size == Size(80, 40));
    REQUIRE(grid.m_column_spacing == -20);
  }

  TEST_CASE("unmeasured_cell_edits") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    auto group = *document.get(scene.m_grid).get_group();
    group.m_repeat_grid->m_cell_size = Size(30.5, 35.5);
    transaction.replace_payload(scene.m_grid, group);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto nodes = std::vector{scene.m_rectangles[0]};
    history.execute(std::make_unique<SetFillCommand>(
      nodes, SolidFill(make_color(0, 0, 255))));
    history.execute(std::make_unique<SetBlendModeCommand>(
      nodes, BlendMode::MULTIPLY));
    REQUIRE(*document.get(scene.m_grid).get_group() == group);
    auto stroke = StrokeEdit();
    stroke.m_width = 8;
    history.execute(std::make_unique<SetStrokeCommand>(nodes, stroke));
    REQUIRE(
      document.get(scene.m_rectangles[2]).get_shape()->m_style.m_stroke->
        m_width == 8);
    auto& grid = *document.get(scene.m_grid).get_group()->m_repeat_grid;
    REQUIRE(grid.m_cell_size == Size(38.5, 39.5));
    REQUIRE(grid.m_column_spacing == 12);
    REQUIRE(grid.m_row_spacing == 6);
  }

  TEST_CASE("cell_placement") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    transaction.replace_header([&] {
      auto header = document.get(scene.m_cells[2]).m_header;
      header.m_transform = make_translation(0, 97);
      return header;
    }());
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(make_bounds_command(
      document, scene.m_rectangles[0], Rect(0, 0, 60, 30)));
    REQUIRE(get_transform(document, scene.m_cells[2]) ==
      make_translation(0, 97));
    history.execute(std::make_unique<SetRepeatGridSpacingCommand>(
      std::vector{scene.m_grid}, Orientation::VERTICAL, 20));
    REQUIRE(get_transform(document, scene.m_cells[2]) ==
      make_translation(0, 120));
  }

  TEST_CASE("cell_overrides") {
    auto document = Document();
    auto scene = build_grid(document);
    auto history = History(document);
    auto text = *document.get(scene.m_texts[2]).get_text();
    text.m_content = Shared(std::u16string(u"Changed"));
    text.m_runs.front().m_length = 7;
    history.execute(std::make_unique<EditTextCommand>(scene.m_texts[2], text));
    REQUIRE(get_content(document, scene.m_texts[0]) == u"One");
    REQUIRE(get_content(document, scene.m_texts[1]) == u"Two");
    REQUIRE(get_content(document, scene.m_texts[2]) == u"Changed");
    auto edit = TextStyleEdit();
    edit.m_size = 20;
    history.execute(std::make_unique<SetTextStyleCommand>(
      std::vector{scene.m_texts[0]}, edit));
    for(auto i = std::size_t(0); i != scene.m_texts.size(); ++i) {
      auto& runs = document.get(scene.m_texts[i]).get_text()->m_runs;
      REQUIRE(runs.size() == 1);
      REQUIRE(runs.front().m_style.m_font.m_size == 20);
      REQUIRE(runs.front().m_length ==
        get_content(document, scene.m_texts[i]).size());
    }
    REQUIRE(get_content(document, scene.m_texts[2]) == u"Changed");
    auto image = ImageFill();
    image.m_image = generate_node_id();
    history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_rectangles[1]}, image));
    REQUIRE(std::holds_alternative<ImageFill>(
      document.get(scene.m_rectangles[1]).get_shape()->m_style.m_fill));
    REQUIRE(std::holds_alternative<ImageFill>(
      document.get(scene.m_rectangles[0]).get_shape()->m_style.m_fill));
    auto other = ImageFill();
    other.m_image = generate_node_id();
    history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_rectangles[1]}, other));
    REQUIRE(document.get(scene.m_rectangles[0]).get_shape()->m_style.m_fill ==
      Fill(image));
    history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_rectangles[1]},
      SolidFill(make_color(0, 0, 255))));
    REQUIRE(std::holds_alternative<SolidFill>(
      document.get(scene.m_rectangles[0]).get_shape()->m_style.m_fill));
  }

  TEST_CASE("cell_auto_name") {
    auto document = Document();
    auto scene = build_grid(document);
    auto names = std::vector<std::string>({"One", "Two", "Three"});
    {
      auto transaction = Transaction(document);
      for(auto i = std::size_t(0); i != scene.m_texts.size(); ++i) {
        auto header = document.get(scene.m_texts[i]).m_header;
        header.m_name = names[i];
        header.m_has_custom_name = false;
        transaction.replace_header(std::move(header));
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(
      std::make_unique<AutoNameCommand>(scene.m_texts[0], "Uno"));
    REQUIRE(document.get(scene.m_texts[0]).m_header.m_name == "Uno");
    REQUIRE(document.get(scene.m_texts[1]).m_header.m_name == "Two");
    REQUIRE(document.get(scene.m_texts[2]).m_header.m_name == "Three");
  }

  TEST_CASE("cell_style") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    auto shape = *document.get(scene.m_rectangles[1]).get_shape();
    shape.m_style.m_fill = SolidFill(make_color(0, 128, 0));
    shape.m_style.m_stroke = Stroke();
    shape.m_style.m_stroke->m_width = 3;
    shape.m_style.m_effects.push_back(DropShadow());
    transaction.replace_payload(scene.m_rectangles[1], Box<Shape>(shape));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto get_style = [&] (std::size_t cell) -> const Style& {
      return document.get(scene.m_rectangles[cell]).get_shape()->m_style;
    };
    history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_rectangles[0]},
      SolidFill(make_color(0, 0, 255))));
    REQUIRE(get_style(1).m_fill == get_style(0).m_fill);
    REQUIRE(get_style(1).m_stroke == shape.m_style.m_stroke);
    REQUIRE(get_style(1).m_effects == shape.m_style.m_effects);
  }

  TEST_CASE("clipped_grid_in_stack") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    auto stack = transaction.append(
      NodeId(), make_header("Stack", make_translation(100, 100)), group);
    auto below = transaction.append(stack,
      make_header("Below", make_translation(0, 111)),
      make_rectangle_shape(100, 10));
    auto grid = Group();
    grid.m_repeat_grid = RepeatGrid(Size(100, 26), 0, 0, 1, 4, Size(100, 103));
    auto grid_id = transaction.append(stack, make_header("Grid"), grid);
    auto texts = std::vector<NodeId>();
    for(auto i = 0; i != 4; ++i) {
      auto cell = transaction.append(grid_id,
        make_header("", make_translation(0, 26 * i)), Group());
      auto text = make_text(u"Label");
      text.m_frame = AreaFrame(Size(100, 26));
      texts.push_back(
        transaction.append(cell, make_header("Text"), std::move(text)));
    }
    auto payload = *document.get(stack).get_group();
    payload.m_stack->m_spacing.emplace(grid_id, 8);
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto color = TextStyleEdit();
    color.m_color = make_color(0, 0, 255);
    history.execute(std::make_unique<SetTextStyleCommand>(
      std::vector{texts.front()}, color));
    REQUIRE(get_transform(document, below) == make_translation(0, 111));
  }

  TEST_CASE("grid_ending_in_gap") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    group.m_stack->m_padding = Margins(5, 5, 5, 5);
    group.m_stack->m_has_background = true;
    auto stack = transaction.append(NodeId(), make_header("Stack"), group);
    auto background = transaction.append(stack,
      make_header("Background", make_translation(-5, -5)),
      make_rectangle_shape(50, 68));
    auto below = transaction.append(stack,
      make_header("Below", make_translation(0, 48)),
      make_rectangle_shape(40, 10));
    auto grid = transaction.append(
      stack, make_header("Grid"), make_rectangle_shape(40, 40));
    auto payload = *document.get(stack).get_group();
    payload.m_stack->m_spacing.emplace(grid, 8);
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    grid = static_cast<const RepeatGridCommand&>(*history.execute(
      std::make_unique<RepeatGridCommand>(std::vector{grid}))).get_grid();
    history.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(100, 55)));
    require_frame(document, grid, Rect(0, 0, 100, 55));
    require_frame(document, below, Rect(0, 63, 40, 10));
    require_frame(document, background, Rect(-5, -5, 110, 83));
  }

  TEST_CASE("cell_group") {
    auto document = Document();
    auto scene = build_grid(document);
    auto history = History(document);
    history.execute(std::make_unique<GroupCommand>(
      std::vector{scene.m_rectangles[0], scene.m_texts[0]}));
    for(auto i = std::size_t(0); i != 3; ++i) {
      auto& cell = document.get(scene.m_cells[i]);
      REQUIRE(cell.m_children.size() == 1);
      REQUIRE(document.get(cell.m_children.front()).m_children ==
        std::vector{scene.m_rectangles[i], scene.m_texts[i]});
    }
    REQUIRE(get_content(document, scene.m_texts[2]) == u"Three");
    history.execute(std::make_unique<UngroupCommand>(
      std::vector{document.get(scene.m_cells[1]).m_children.front()}));
    for(auto i = std::size_t(0); i != 3; ++i) {
      REQUIRE(document.get(scene.m_cells[i]).m_children ==
        std::vector{scene.m_rectangles[i], scene.m_texts[i]});
    }
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    for(auto i = std::size_t(0); i != 3; ++i) {
      REQUIRE(document.get(scene.m_cells[i]).m_children ==
        std::vector{scene.m_rectangles[i], scene.m_texts[i]});
    }
  }

  TEST_CASE("cell_stack_arrangement") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    auto stacks = std::vector<NodeId>();
    auto lows = std::vector<NodeId>();
    auto highs = std::vector<NodeId>();
    for(auto i = std::size_t(0); i != 3; ++i) {
      auto group = Group();
      group.m_stack = Stack(Orientation::VERTICAL);
      auto stack = transaction.append(scene.m_cells[i],
        make_header("Stack"), group);
      lows.push_back(transaction.append(stack,
        make_header("Low", make_translation(0, 20)),
        make_rectangle_shape(10, 10)));
      highs.push_back(transaction.append(stack,
        make_header("High"), make_rectangle_shape(10, 10)));
      stacks.push_back(stack);
    }
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{highs[1]}));
    auto expected = document.get(lows[1]).m_header.m_transform;
    for(auto i = std::size_t(0); i != 3; ++i) {
      REQUIRE(document.get(stacks[i]).m_children == std::vector{lows[i]});
      REQUIRE(document.get(lows[i]).m_header.m_transform == expected);
    }
  }

  TEST_CASE("cell_stack_reorder") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    auto stacks = std::vector<NodeId>();
    auto items = std::vector<std::vector<NodeId>>();
    for(auto i = std::size_t(0); i != 3; ++i) {
      auto group = Group();
      group.m_stack = Stack(Orientation::VERTICAL);
      auto stack = transaction.append(
        scene.m_cells[i], make_header("Stack", make_translation(60, 0)),
        group);
      stacks.push_back(stack);
      auto& layers = items.emplace_back();
      layers.push_back(transaction.append(stack,
        make_header("Low", make_translation(0, 60)),
        make_rectangle_shape(10, 30)));
      layers.push_back(transaction.append(stack,
        make_header("Middle", make_translation(0, 26)),
        make_rectangle_shape(10, 20)));
      layers.push_back(transaction.append(stack,
        make_header("High"), make_rectangle_shape(10, 10)));
      group.m_stack->m_spacing.emplace(layers[2], 16);
      group.m_stack->m_spacing.emplace(layers[1], 14);
      transaction.replace_payload(stack, group);
    }
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto require_cells = [&] (const std::vector<std::size_t>& order) {
      auto& expected = document.get(stacks[1]).get_group()->m_stack->m_spacing;
      for(auto i = std::size_t(0); i != 3; ++i) {
        auto children = std::vector<NodeId>();
        for(auto index : order) {
          children.push_back(items[i][index]);
        }
        REQUIRE(document.get(stacks[i]).m_children == children);
        auto& spacing = document.get(stacks[i]).get_group()->m_stack->m_spacing;
        REQUIRE(spacing.size() == expected.size());
        for(auto j = std::size_t(0); j != 3; ++j) {
          REQUIRE(get_transform(document, items[i][j]) ==
            get_transform(document, items[1][j]));
          REQUIRE(spacing.contains(items[i][j]) ==
            expected.contains(items[1][j]));
          if(spacing.contains(items[i][j])) {
            REQUIRE(spacing.at(items[i][j]) == expected.at(items[1][j]));
          }
        }
      }
    };
    SUBCASE("moved") {
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{items[1][2]}, Point(0, 40)));
      require_cells({0, 2, 1});
    }
    SUBCASE("moved_last") {
      history.execute(std::make_unique<TranslateCommand>(
        std::vector{items[1][2]}, Point(0, 90)));
      require_cells({2, 0, 1});
    }
    SUBCASE("aligned") {
      history.execute(std::make_unique<AlignCommand>(
        std::vector{items[1][1], items[1][0]}, ObjectAlignment::BOTTOM,
        estimate_text_bounds));
      require_cells({1, 0, 2});
    }
    REQUIRE(history.undo());
    require_cells({0, 1, 2});
  }

  TEST_CASE("cell_last_stack_margin") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    auto stacks = std::vector<NodeId>();
    auto lows = std::vector<NodeId>();
    auto highs = std::vector<NodeId>();
    for(auto i = std::size_t(0); i != 3; ++i) {
      auto group = Group();
      group.m_stack = Stack(Orientation::VERTICAL);
      auto stack = transaction.append(scene.m_cells[i],
        make_header("Stack"), group);
      lows.push_back(transaction.append(stack,
        make_header("Low", make_translation(0, 20)),
        make_rectangle_shape(10, 10)));
      highs.push_back(transaction.append(stack,
        make_header("High"), make_rectangle_shape(10, 10)));
      group.m_stack->m_spacing.emplace(highs.back(), 10);
      group.m_stack->m_spacing.emplace(lows.back(), 7);
      transaction.replace_payload(stack, group);
      stacks.push_back(stack);
    }
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(make_bounds_command(
      document, highs[1], Rect(0, 0, 10, 15), estimate_text_bounds));
    for(auto i = std::size_t(0); i != 3; ++i) {
      auto& spacing = document.get(stacks[i]).get_group()->m_stack->m_spacing;
      REQUIRE(spacing.at(lows[i]) == 7);
    }
  }

  TEST_CASE("cell_background_removal") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    auto backgrounds = std::vector<NodeId>();
    auto lows = std::vector<NodeId>();
    for(auto i = std::size_t(0); i != 3; ++i) {
      auto group = Group();
      group.m_stack = Stack(Orientation::VERTICAL);
      group.m_stack->m_has_background = true;
      group.m_stack->m_padding = Margins(5, 5, 5, 5);
      auto stack = transaction.append(
        scene.m_cells[i], make_header("Stack"), group);
      backgrounds.push_back(transaction.append(stack,
        make_header("Background"), make_rectangle_shape(20, 30)));
      lows.push_back(transaction.append(stack,
        make_header("Low", make_translation(5, 15)),
        make_rectangle_shape(10, 10)));
      transaction.append(stack, make_header("High", make_translation(5, 5)),
        make_rectangle_shape(10, 10));
    }
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(
      std::make_unique<DeleteCommand>(std::vector{backgrounds[1]}));
    for(auto i = std::size_t(0); i != 3; ++i) {
      auto& stack = document.get(document.get(lows[i]).m_parent);
      REQUIRE(stack.m_children.size() == 2);
      REQUIRE(!stack.get_group()->m_stack->m_has_background);
      require_frame(document, lows[i], Rect(5, 15, 10, 10));
    }
  }

  TEST_CASE("inner_cell") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto outer = Group();
    outer.m_repeat_grid =
      RepeatGrid(Size(40, 100), 20, 10, 1, 2, Size(40, 210));
    auto grid = transaction.append(
      NodeId(), make_header("Outer", make_translation(100, 100)), outer);
    auto inner = Group();
    inner.m_repeat_grid =
      RepeatGrid(Size(40, 40), 20, 20, 1, 2, Size(40, 100));
    auto outer_cells = std::vector<NodeId>();
    auto extras = std::vector<NodeId>();
    auto grids = std::vector<NodeId>();
    auto cells = std::vector<NodeId>();
    auto dots = std::vector<NodeId>();
    for(auto i = 0; i != 2; ++i) {
      auto cell = transaction.append(
        grid, make_header("", make_translation(0, 110 * i)), Group());
      outer_cells.push_back(cell);
      extras.push_back(transaction.append(
        cell, make_header("Extra"), make_rectangle_shape(10, 10)));
      grids.push_back(transaction.append(cell, make_header("Inner"), inner));
      for(auto j = 0; j != 2; ++j) {
        cells.push_back(transaction.append(grids.back(),
          make_header("", make_translation(0, 60 * j)), Group()));
        dots.push_back(transaction.append(cells.back(),
          make_header("Dot"), make_rectangle_shape(40, 40)));
      }
    }
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(std::make_unique<SetOpacityCommand>(
      std::vector{dots[1]}, 0.5));
    for(auto& dot : dots) {
      REQUIRE(document.get(dot).m_header.m_opacity == 0.5);
    }
    history.execute(
      std::make_unique<DuplicateCommand>(std::vector{dots[2]}));
    for(auto& cell : cells) {
      REQUIRE(document.get(cell).m_children.size() == 2);
    }
    for(auto& id : grids) {
      REQUIRE(document.get(id).m_children.size() == 2);
    }
    history.execute(std::make_unique<ReparentCommand>(
      std::vector{extras[0]}, cells[0], 0));
    for(auto& cell : cells) {
      REQUIRE(document.get(cell).m_children.size() == 3);
    }
    for(auto i = std::size_t(0); i != 2; ++i) {
      REQUIRE(document.get(outer_cells[i]).m_children ==
        std::vector{grids[i]});
    }
  }

  TEST_CASE("cell_new_text") {
    auto document = Document();
    auto scene = build_grid(document);
    auto history = History(document);
    auto insertion = TextInsertion();
    insertion.m_header = make_header("", make_translation(5, 5));
    insertion.m_header.m_id = generate_node_id();
    insertion.m_parent = scene.m_cells[1];
    auto id = insertion.m_header.m_id;
    auto text = make_cell_text(u"");
    text.m_runs.clear();
    history.execute(std::make_unique<EditTextCommand>(insertion, text));
    history.merge(
      std::make_unique<EditTextCommand>(id, make_cell_text(u"New")));
    auto get_text = [&] (std::size_t cell) -> const Text& {
      auto& children = document.get(scene.m_cells[cell]).m_children;
      REQUIRE(children.size() == 3);
      return *document.get(children.back()).get_text();
    };
    for(auto i = std::size_t(0); i != 3; ++i) {
      REQUIRE(*get_text(i).m_content == u"New");
      REQUIRE(get_text(i).m_runs == get_text(1).m_runs);
    }
    history.seal();
    history.execute(
      std::make_unique<EditTextCommand>(id, make_cell_text(u"Other")));
    REQUIRE(*get_text(1).m_content == u"Other");
    REQUIRE(*get_text(0).m_content == u"New");
    REQUIRE(history.undo());
    REQUIRE(history.undo());
    history.execute(std::make_unique<EditTextCommand>(insertion, text));
    history.merge(std::make_unique<EditTextCommand>(id));
    for(auto& cell : scene.m_cells) {
      REQUIRE(document.get(cell).m_children.size() == 2);
    }
  }

  TEST_CASE("cell_text_color") {
    auto document = Document();
    auto scene = build_grid(document);
    auto color = make_color(0, 0, 255);
    {
      auto transaction = Transaction(document);
      auto text = *document.get(scene.m_texts[1]).get_text();
      text.m_style.m_fill = SolidFill(color);
      text.m_base_style.m_color = color;
      text.m_runs.front().m_style.m_color = color;
      transaction.replace_payload(scene.m_texts[1], text);
      transaction.commit();
    }
    document.clear_history();
    auto history = History(document);
    auto require_text = [&] (double size) {
      auto& text = *document.get(scene.m_texts[1]).get_text();
      REQUIRE(text.m_style.m_fill == Fill(SolidFill(color)));
      REQUIRE(text.m_base_style.m_color == color);
      REQUIRE(text.m_base_style.m_font.m_size == size);
      REQUIRE(text.m_runs.front().m_style.m_color == color);
      REQUIRE(text.m_runs.front().m_style.m_font.m_size == size);
    };
    for(auto size : {20.0, 30.0}) {
      auto edit = TextStyleEdit();
      edit.m_size = size;
      REQUIRE(history.merge(std::make_unique<SetTextStyleCommand>(
        std::vector{scene.m_texts[0]}, edit)));
      require_text(size);
    }
    auto edit = TextStyleEdit();
    color = make_color(0, 255, 0);
    edit.m_color = color;
    REQUIRE(history.execute(std::make_unique<SetTextStyleCommand>(
      std::vector{scene.m_texts[0]}, edit)));
    require_text(30);
  }

  TEST_CASE("cell_component_content") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    auto label = transaction.append(NodeId(),
      make_header("Label", make_translation(300, 0)), make_cell_text(u"A"));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    auto made = history.execute(
      std::make_unique<MakeComponentCommand>(std::vector{label}));
    auto component =
      static_cast<const MakeComponentCommand&>(*made).get_component();
    history.execute(std::make_unique<InsertInstanceCommand>(
      component, scene.m_cells[0], make_translation(0, 30)));
    auto get_caption = [&] (std::size_t index) {
      auto& instance = document.get(document.get(scene.m_cells[index]).
        m_children.back());
      REQUIRE(instance.get_group()->m_component_instance);
      return instance.m_children.front();
    };
    auto get_size = [&] (std::size_t index) {
      auto id = get_caption(index);
      if(auto resolution = resolve_reference(document.get_nodes(), id)) {
        id = resolution->m_source;
      }
      return get_runs(*document.get(id).get_text()).front().
        m_style.m_font.m_size;
    };
    auto size = get_size(2);
    history.execute(make_instance_edit(document, std::vector{get_caption(2)},
      std::make_unique<SetFillCommand>(std::vector{get_caption(2)},
        SolidFill(make_color(0, 0, 255)))));
    auto edit = TextStyleEdit();
    edit.m_size = size + 8;
    history.execute(make_instance_edit(document, std::vector{get_caption(1)},
      std::make_unique<SetTextStyleCommand>(
        std::vector{get_caption(1)}, edit)));
    REQUIRE(get_size(1) == size + 8);
    REQUIRE(get_size(0) == size);
    REQUIRE(get_size(2) == size);
  }

  TEST_CASE("cell_stack_structure") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    auto cell = *document.get(scene.m_cells[1]).get_group();
    cell.m_stack = Stack(Orientation::VERTICAL);
    cell.m_stack->m_spacing.emplace(scene.m_texts[1], -20);
    transaction.replace_payload(scene.m_cells[1], cell);
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(
      std::make_unique<GroupCommand>(std::vector{scene.m_texts[0]}));
    auto& children = document.get(scene.m_cells[1]).m_children;
    REQUIRE(std::find(children.begin(), children.end(), scene.m_texts[1]) ==
      children.end());
    for(auto& entry :
        document.get(scene.m_cells[1]).get_group()->m_stack->m_spacing) {
      REQUIRE(std::find(children.begin(), children.end(), entry.first) !=
        children.end());
    }
  }

  TEST_CASE("cell_stack_duplicate") {
    auto document = Document();
    auto scene = build_grid(document);
    auto transaction = Transaction(document);
    for(auto i = 0; i != 3; ++i) {
      auto cell = *document.get(scene.m_cells[i]).get_group();
      cell.m_stack = Stack(Orientation::VERTICAL);
      cell.m_stack->m_spacing.emplace(scene.m_rectangles[i], 4);
      transaction.replace_payload(scene.m_cells[i], cell);
    }
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    REQUIRE(history.execute(
      std::make_unique<DuplicateCommand>(std::vector{scene.m_rectangles[0]})));
    for(auto i = 1; i != 3; ++i) {
      auto& cell = document.get(scene.m_cells[i]);
      REQUIRE(cell.m_children.size() == 3);
      auto& source = document.get(scene.m_cells[0]);
      auto& expected = source.get_group()->m_stack->m_spacing;
      auto& spacing = cell.get_group()->m_stack->m_spacing;
      REQUIRE(spacing.size() == expected.size());
      for(auto j = std::size_t(0); j != 3; ++j) {
        auto& child = cell.m_children[j];
        REQUIRE(!document.get(child).m_header.m_stack_margin);
        auto entry = expected.find(source.m_children[j]);
        REQUIRE(spacing.contains(child) == (entry != expected.end()));
        if(entry != expected.end()) {
          REQUIRE(spacing.at(child) == doctest::Approx(entry->second));
        }
      }
    }
  }

  TEST_CASE("cell_structure") {
    auto document = Document();
    auto scene = build_grid(document);
    auto history = History(document);
    auto command = history.execute(std::make_unique<InsertNodeCommand>(
      "Ellipse", scene.m_cells[0], make_header("Dot", make_translation(5, 5)),
      make_rectangle_shape(4, 4)));
    auto dot = static_cast<const InsertNodeCommand&>(*command).get_node();
    for(auto& cell : scene.m_cells) {
      auto& children = document.get(cell).m_children;
      REQUIRE(children.size() == 3);
      REQUIRE(document.get(children.back()).m_header.m_name == "Dot");
      REQUIRE(get_frame(document, children.back()) == Rect(5, 5, 4, 4));
    }
    auto copy = document.get(scene.m_cells[2]).m_children.back();
    REQUIRE(copy != dot);
    history.execute(std::make_unique<DeleteCommand>(std::vector{copy}));
    for(auto& cell : scene.m_cells) {
      REQUIRE(document.get(cell).m_children.size() == 2);
    }
    history.undo();
    history.undo();
    REQUIRE(document.get(scene.m_cells[1]).m_children.size() == 2);
  }

  TEST_CASE("cell_stack_structure") {
    auto document = Document();
    auto scene = build_grid(document);
    {
      auto transaction = Transaction(document);
      for(auto i = std::size_t(0); i != scene.m_cells.size(); ++i) {
        auto group = *document.get(scene.m_cells[i]).get_group();
        group.m_stack = Stack(Orientation::VERTICAL);
        group.m_stack->m_spacing.emplace(scene.m_texts[i], 0);
        transaction.replace_payload(scene.m_cells[i], group);
      }
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<GroupCommand>(
      std::vector{scene.m_texts[0]}));
    for(auto& cell : scene.m_cells) {
      auto& node = document.get(cell);
      auto& spacing = node.get_group()->m_stack->m_spacing;
      REQUIRE(spacing.size() == 1);
      auto& item = spacing.begin()->first;
      REQUIRE(document.get(item).m_parent == cell);
      REQUIRE(document.get(item).get_group());
      REQUIRE(spacing.begin()->second == 0);
    }
  }

  TEST_CASE("diverged_cell_stack") {
    auto document = Document();
    auto scene = build_grid(document);
    {
      auto transaction = Transaction(document);
      auto group = *document.get(scene.m_cells[1]).get_group();
      group.m_stack = Stack(Orientation::VERTICAL);
      group.m_stack->m_spacing.emplace(scene.m_texts[1], 0);
      transaction.replace_payload(scene.m_cells[1], group);
      transaction.commit();
      document.clear_history();
    }
    auto history = History(document);
    history.execute(std::make_unique<GroupCommand>(
      std::vector{scene.m_texts[0]}));
    auto& cell = document.get(scene.m_cells[1]);
    for(auto& entry : cell.get_group()->m_stack->m_spacing) {
      auto item = document.find(entry.first);
      REQUIRE(item);
      REQUIRE(item->m_parent == scene.m_cells[1]);
    }
  }

  TEST_CASE("unedited_layouts") {
    auto document = Document();
    auto scene = build_stack(document, Orientation::VERTICAL);
    auto transaction = Transaction(document);
    set_transform(document, transaction, scene.m_a, make_translation(0, 93));
    transaction.commit();
    document.clear_history();
    auto history = History(document);
    history.execute(std::make_unique<SetFillCommand>(
      std::vector{scene.m_a}, SolidFill(make_color(0, 255, 0))));
    require_frame(document, scene.m_a, Rect(0, 93, 100, 20));
    REQUIRE(!refresh_layouts(document, ChangeSet(), LayoutOptions()));
    history.execute(
      make_bounds_command(document, scene.m_c, Rect(0, 0, 100, 45)));
    require_frame(document, scene.m_b, Rect(0, 55, 100, 30));
    require_frame(document, scene.m_a, Rect(0, 98, 100, 20));
  }

  TEST_CASE("former_state") {
    struct Row {
      NodeId m_item;
      NodeId m_shape;
      NodeId m_last;
    };
    auto label = make_text(u"Label");
    label.m_frame = PositionedFrame();
    auto build = [&] (Document& document) {
      auto rows = std::vector<Row>();
      auto transaction = Transaction(document);
      for(auto i = 0; i != 400; ++i) {
        auto group = Group();
        group.m_stack = Stack(Orientation::VERTICAL);
        auto stack = transaction.append(
          NodeId(), make_header("Stack", make_translation(100 * i, 0)), group);
        auto last = transaction.append(stack,
          make_header("Last", make_translation(0, 30)),
          make_rectangle_shape(10, 10));
        auto item = transaction.append(stack, make_header("Item"), Group());
        auto shape = transaction.append(
          item, make_header("Shape"), make_rectangle_shape(10, 10));
        transaction.append(item, make_header("Text"), label);
        rows.push_back(Row(item, shape, last));
      }
      transaction.commit();
      return rows;
    };
    auto edit = [] (Document& document, const std::vector<Row>& rows,
        int step) {
      auto changes = ChangeSet();
      auto transaction = Transaction(document);
      for(auto& row : rows) {
        transaction.replace_payload(
          row.m_shape, make_rectangle_shape(10, 10 + 10 * step));
        changes.m_modified.push_back(
          NodeChange(row.m_shape, ChangeMask::GEOMETRY));
      }
      if(step == 1) {
        transaction.commit();
      } else {
        transaction.amend();
      }
      REQUIRE(refresh_layouts(document, changes, LayoutOptions()));
    };
    auto document = Document();
    auto rows = build(document);
    auto expected = Document();
    auto expected_rows = build(expected);
    auto state = FormerState();
    for(auto step = 1; step != 4; ++step) {
      {
        auto memo = FormerStateMemo(document, state);
        edit(document, rows, step);
      }
      edit(expected, expected_rows, step);
      for(auto i = std::size_t(0); i != rows.size(); ++i) {
        REQUIRE(get_transform(document, rows[i].m_item) == Matrix());
        REQUIRE(get_transform(document, rows[i].m_last) ==
          get_transform(expected, expected_rows[i].m_last));
      }
    }
  }

  TEST_CASE("padded_scroll_group") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_padding = Padding(Margins(10, 10, 10, 10));
    group.m_padding->m_has_background = true;
    auto panel = transaction.append(NodeId(), make_header("Panel"), group);
    auto background = transaction.append(panel,
      make_header("Background", make_translation(-10, -10)),
      make_rectangle_shape(120, 70));
    auto scroll = Group();
    scroll.m_scroll_group =
      ScrollGroup(ScrollDirection::VERTICAL, Size(100, 50));
    auto viewport =
      transaction.append(panel, make_header("Viewport"), scroll);
    auto bottom = transaction.append(viewport, make_header("Bottom"),
      make_rectangle_shape(100, 200));
    transaction.append(viewport, make_header("Top"),
      make_rectangle_shape(100, 20));
    transaction.commit();
    document.clear_history();
    auto expected = get_frame(document, background);
    auto history = History(document);
    history.execute(std::make_unique<ArrangeCommand>(
      std::vector{bottom}, Arrangement::BRING_TO_FRONT));
    REQUIRE(get_frame(document, background) == expected);
  }
}
