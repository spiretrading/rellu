#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <doctest/doctest.h>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CornerRadiusCommands.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Prototype/InteractionCommands.hpp"
#include "Rellu/Tools/SelectTool.hpp"
#include "Rellu/Tools/SmartGuides.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  struct Board {
    NodeId m_artboard;
    NodeId m_group;
    NodeId m_first;
    NodeId m_second;
    NodeId m_rectangle;
    NodeId m_locked;
  };

  NodeId add_rectangle(Transaction& transaction, const NodeId& parent,
      const Rect& rect) {
    return transaction.append(parent, make_header("Rectangle",
      make_translation(rect.m_x, rect.m_y)),
      make_rectangle_shape(rect.m_width, rect.m_height));
  }

  Board build_board(Document& document) {
    auto board = Board();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(100, 100, 600, 400);
    artboard.m_background = SolidFill(make_color(255, 255, 255));
    board.m_artboard =
      transaction.append(NodeId(), make_header("Board"), artboard);
    board.m_group = transaction.append(board.m_artboard,
      make_header("Group", make_translation(50, 50)), Group());
    board.m_first =
      add_rectangle(transaction, board.m_group, Rect(0, 0, 40, 40));
    board.m_second =
      add_rectangle(transaction, board.m_group, Rect(60, 0, 40, 40));
    board.m_rectangle =
      add_rectangle(transaction, board.m_artboard, Rect(300, 50, 100, 50));
    board.m_locked =
      add_rectangle(transaction, board.m_artboard, Rect(300, 200, 50, 50));
    auto header = document.get(board.m_locked).m_header;
    header.m_is_locked = true;
    transaction.replace_header(header);
    transaction.commit();
    document.clear_history();
    return board;
  }

  PointerEvent make_event(Point position, Qt::MouseButton button,
      Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers) {
    return PointerEvent(position, button, buttons, modifiers);
  }

  void click(ToolManager& tools, Point position,
      Qt::KeyboardModifiers modifiers = {}) {
    tools.press(
      make_event(position, Qt::LeftButton, Qt::LeftButton, modifiers));
    tools.release(
      make_event(position, Qt::LeftButton, Qt::NoButton, modifiers));
  }

  void hover(ToolManager& tools, Point position,
      Qt::KeyboardModifiers modifiers = {}) {
    tools.move(make_event(position, Qt::NoButton, Qt::NoButton, modifiers));
  }

  void drag_to(ToolManager& tools, Point from, Point to,
      Qt::KeyboardModifiers modifiers = {}) {
    for(auto i = 1; i <= 4; ++i) {
      tools.move(make_event(interpolate(from, to, i / 4.0), Qt::NoButton,
        Qt::LeftButton, modifiers));
    }
  }

  void drag(ToolManager& tools, Point from, Point to,
      Qt::KeyboardModifiers modifiers = {}) {
    tools.press(make_event(from, Qt::LeftButton, Qt::LeftButton, modifiers));
    drag_to(tools, from, to, modifiers);
    tools.release(make_event(to, Qt::LeftButton, Qt::NoButton, modifiers));
  }

  void type(ToolManager& tools, int key, Qt::KeyboardModifiers modifiers = {},
      bool is_repeat = false) {
    tools.key_press(KeyEvent(key, modifiers, is_repeat));
    tools.key_release(KeyEvent(key, modifiers, is_repeat));
  }

  Rect get_bounds(const Document& document, const NodeId& id) {
    return *get_world_bounds(document, id);
  }

  void require_near(Point actual, Point expected) {
    REQUIRE(actual.m_x == doctest::Approx(expected.m_x));
    REQUIRE(actual.m_y == doctest::Approx(expected.m_y));
  }

  struct WideningSnap : SnapService {
    std::vector<SnapSide> m_sides;

    Rect snap_box(const Rect& box, SnapSide horizontal, SnapSide vertical,
        const std::optional<Size>& aspect,
        Qt::KeyboardModifiers modifiers) override {
      m_sides.push_back(horizontal);
      return Rect(box.m_x - 2, box.m_y, box.m_width + 4, box.m_height);
    }
  };

  std::vector<Point> get_handle_centers(const CanvasOverlay& overlay) {
    auto centers = std::vector<Point>();
    for(auto& shape : overlay.m_shapes) {
      if(shape.m_radius == HandleLayout::HANDLE_OUTER_RADIUS &&
          shape.m_fill == make_color(255, 255, 255)) {
        centers.push_back(shape.m_center);
      }
    }
    return centers;
  }

  void require_sizes(const CanvasOverlay& overlay) {
    for(auto& shape : overlay.m_shapes) {
      if(shape.m_radius > 0) {
        REQUIRE(shape.m_size ==
          Size(2 * shape.m_radius, 2 * shape.m_radius));
      } else {
        REQUIRE(shape.m_size.m_height == 1);
      }
    }
  }
}

TEST_SUITE("SelectTool") {
  TEST_CASE("flow_label") {
    auto document = Document();
    auto board = build_board(document);
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(800, 100, 300, 400);
    auto next = transaction.append(NodeId(), make_header("Next"), artboard);
    transaction.commit();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1200, 800));
    auto count = tools.draw().m_images.size();
    editor.execute(std::make_unique<AddInteractionCommand>(Interaction(
      NodeId(), board.m_rectangle, TapTrigger(),
      ArtboardTransition(next, make_default_animation()))));
    editor.execute(std::make_unique<AddFlowCommand>(board.m_artboard, "Tour"));
    REQUIRE(tools.draw().m_images.size() == count + 1);
    auto& context = tools.get_context();
    auto& labels = context.get_flow_labels();
    auto& selection = editor.get_selection();
    auto label = labels.get_label(context, board.m_artboard)->get_center();
    REQUIRE(!labels.is_focused(context, board.m_artboard));
    click(tools, label);
    REQUIRE(selection.get_nodes() == std::vector{next, board.m_artboard});
    REQUIRE(labels.is_focused(context, board.m_artboard));
    selection.select(board.m_rectangle);
    REQUIRE(!labels.is_focused(context, board.m_artboard));
    drag(tools, label, label + Point(0, 200));
    REQUIRE(document.get(board.m_artboard).get_artboard()->m_frame ==
      Rect(100, 300, 600, 400));
    REQUIRE(document.get(next).get_artboard()->m_frame ==
      Rect(800, 300, 300, 400));
    tools.set_view(make_translation(0, 2000), 1, Size(1200, 800));
    REQUIRE(tools.draw().m_images.empty());
  }

  TEST_CASE("click") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    click(tools, Point(160, 160));
    REQUIRE(selection.get_nodes() == std::vector{board.m_group});
    click(tools, Point(420, 170));
    REQUIRE(selection.get_nodes() == std::vector{board.m_rectangle});
    click(tools, Point(300, 400));
    REQUIRE(selection.is_empty());
    REQUIRE(editor.get_context().get_artboard() == board.m_artboard);
    click(tools, Point(420, 170));
    click(tools, Point(50, 50));
    REQUIRE(selection.is_empty());
    click(tools, Point(420, 320));
    REQUIRE(selection.get_nodes() == std::vector{board.m_locked});
  }

  TEST_CASE("enter_edits") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 400, 300);
    auto board =
      transaction.append(NodeId(), make_header("Board"), artboard);
    auto first = transaction.append(board, make_header("First",
      make_translation(20, 20)), make_rectangle_shape(50, 50));
    auto second = transaction.append(board, make_header("Second",
      make_translation(120, 20)), make_rectangle_shape(50, 50));
    auto label = transaction.append(board, make_header("Label",
      make_translation(20, 120)), make_text(u"Label"));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    selection.select(std::vector{first, label});
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Return, Qt::NoModifier)));
    REQUIRE(tools.get_tool_name() == "text");
    REQUIRE(selection.get_nodes() == std::vector{label});
    REQUIRE(editor.get_text_selection().get_node() == label);
    tools.set_tool("select");
    selection.select(std::vector{second, first});
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Enter, Qt::NoModifier)));
    REQUIRE(tools.get_tool_name() == "path_edit");
    REQUIRE(selection.get_nodes() == std::vector{second});
  }

  TEST_CASE("double_click") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    auto& context = editor.get_context();
    click(tools, Point(160, 160));
    tools.double_click(make_event(Point(160, 160), Qt::LeftButton,
      Qt::LeftButton, Qt::NoModifier));
    tools.release(make_event(
      Point(160, 160), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(context.get_container() == board.m_group);
    REQUIRE(selection.get_nodes() == std::vector{board.m_first});
    click(tools, Point(220, 160));
    REQUIRE(selection.get_nodes() == std::vector{board.m_second});
    REQUIRE(context.get_container() == board.m_group);
    type(tools, Qt::Key_Escape);
    REQUIRE(context.get_container().is_nil());
    REQUIRE(selection.get_nodes() == std::vector{board.m_group});
    type(tools, Qt::Key_Escape);
    REQUIRE(selection.is_empty());
    tools.double_click(make_event(Point(160, 160), Qt::LeftButton,
      Qt::LeftButton, Qt::NoModifier));
    click(tools, Point(420, 170));
    REQUIRE(context.get_container().is_nil());
    REQUIRE(selection.get_nodes() == std::vector{board.m_rectangle});
  }

  TEST_CASE("boolean_group") {
    auto document = Document();
    auto board = build_board(document);
    auto third = NodeId();
    {
      auto transaction = Transaction(document);
      third = add_rectangle(transaction, board.m_group, Rect(120, 0, 40, 40));
      add_rectangle(transaction, board.m_group, Rect(0, 100, 40, 40));
      transaction.commit();
    }
    auto editor = Editor(document);
    editor.get_context().restore_container(board.m_group);
    auto combine = [&] (const NodeId& first, const NodeId& second) {
      return static_cast<const BooleanCommand&>(*editor.execute(
        std::make_unique<BooleanCommand>(std::vector{first, second},
          CompoundOperation::UNION))).get_compound();
    };
    auto inner = combine(board.m_first, board.m_second);
    auto outer = combine(inner, third);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    auto& context = editor.get_context();
    selection.clear();
    context.restore_container(NodeId());
    auto double_click = [&] (Point position) {
      click(tools, position);
      tools.double_click(make_event(
        position, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
      tools.release(make_event(
        position, Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    };
    click(tools, Point(290, 170));
    REQUIRE(selection.get_nodes() == std::vector{board.m_group});
    double_click(Point(290, 170));
    REQUIRE(selection.get_nodes() == std::vector{outer});
    REQUIRE(context.get_container() == board.m_group);
    double_click(Point(290, 170));
    REQUIRE(selection.get_nodes() == std::vector{third});
    REQUIRE(context.get_container() == outer);
    double_click(Point(170, 170));
    REQUIRE(selection.get_nodes() == std::vector{board.m_first});
    REQUIRE(context.get_container() == inner);
    REQUIRE(tools.get_tool_name() == "select");
    type(tools, Qt::Key_Escape);
    REQUIRE(selection.get_nodes() == std::vector{inner});
    selection.clear();
    context.restore_container(NodeId());
    click(tools, Point(230, 170), Qt::ControlModifier);
    REQUIRE(selection.get_nodes() == std::vector{board.m_second});
    REQUIRE(context.get_container() == inner);
    click(tools, Point(290, 170), Qt::ControlModifier | Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == std::vector{inner, third});
    REQUIRE(context.get_container() == outer);
  }

  TEST_CASE("boolean_group_of_copy") {
    auto document = Document();
    auto board = build_board(document);
    {
      auto transaction = Transaction(document);
      add_rectangle(transaction, board.m_group, Rect(0, 100, 40, 40));
      transaction.commit();
    }
    auto editor = Editor(document);
    editor.get_context().restore_container(board.m_group);
    editor.execute(std::make_unique<BooleanCommand>(
      std::vector{board.m_first, board.m_second}, CompoundOperation::UNION));
    auto component = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{board.m_group}))).
        get_component();
    auto instance = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(component, board.m_artboard,
        make_translation(50, 250)))).get_instance();
    auto compound = document.get_children(instance).front();
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    click(tools, Point(230, 370), Qt::ControlModifier);
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector{document.get_children(compound).back()});
    REQUIRE(editor.get_context().get_container() == compound);
  }

  TEST_CASE("entered_group_of_copy") {
    auto document = Document();
    auto board = build_board(document);
    auto inner = NodeId();
    {
      auto transaction = Transaction(document);
      inner = transaction.append(board.m_group,
        make_header("Inner", make_translation(0, 60)), Group());
      add_rectangle(transaction, inner, Rect(0, 0, 40, 40));
      add_rectangle(transaction, inner, Rect(60, 0, 40, 40));
      transaction.commit();
    }
    auto editor = Editor(document);
    auto is_grid = false;
    SUBCASE("group") {}
    SUBCASE("repeat_grid") {
      is_grid = true;
      REQUIRE(editor.execute(
        std::make_unique<RepeatGridCommand>(std::vector{inner})));
    }
    auto component = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{board.m_group}))).
        get_component();
    auto instance = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(component, board.m_artboard,
        make_translation(50, 250)))).get_instance();
    auto nested = document.get_children(instance).back();
    auto container = nested;
    if(is_grid) {
      container = document.get_children(nested).front();
    }
    auto leaf = document.get_children(container).front();
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    auto& context = editor.get_context();
    auto double_click = [&] {
      click(tools, Point(170, 430));
      tools.double_click(make_event(Point(170, 430), Qt::LeftButton,
        Qt::LeftButton, Qt::NoModifier));
      tools.release(make_event(
        Point(170, 430), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    };
    double_click();
    REQUIRE(context.get_container() == instance);
    REQUIRE(selection.get_nodes() == std::vector{nested});
    double_click();
    REQUIRE(context.get_container() == container);
    REQUIRE(selection.get_nodes() == std::vector{leaf});
    REQUIRE(document.get(nested).get_reference());
    type(tools, Qt::Key_Escape);
    REQUIRE(context.get_container() == instance);
    REQUIRE(selection.get_nodes() == std::vector{nested});
    if(!is_grid) {
      double_click();
      tools.set_tool("rectangle");
      drag(tools, Point(260, 420), Point(280, 440));
      REQUIRE(document.get(selection.get_primary()).m_parent == nested);
      REQUIRE(get_bounds(document, selection.get_primary()) ==
        Rect(260, 420, 20, 20));
      REQUIRE(document.get_children(inner).size() == 2);
      REQUIRE(editor.undo());
      REQUIRE(document.get(nested).get_reference());
      REQUIRE(document.get_children(nested).size() == 2);
    }
  }

  TEST_CASE("instance_text") {
    auto document = Document();
    auto board = build_board(document);
    auto instance = NodeId();
    {
      auto transaction = Transaction(document);
      auto master = transaction.insert_root(make_header("Label"), Group());
      transaction.append(master, make_header("Text"), make_text(u"Label"));
      auto component = Component();
      component.m_name = "Label";
      component.m_master = master;
      auto id = transaction.add_component(component);
      instance = insert_instance(document, transaction, id, board.m_artboard,
        document.get_children(board.m_artboard).size(),
        make_translation(50, 200));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto reference = document.get(instance).m_children.front();
    for(auto i = 0; i != 2; ++i) {
      tools.double_click(make_event(Point(170, 315), Qt::LeftButton,
        Qt::LeftButton, Qt::NoModifier));
      tools.release(make_event(
        Point(170, 315), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    }
    REQUIRE(editor.get_context().get_container() == instance);
    REQUIRE(document.get(reference).get_text());
    REQUIRE(tools.get_tool_name() == "text");
    REQUIRE(editor.get_history().get_undo_label() == "Edit Text");
  }

  TEST_CASE("deep_select") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    click(tools, Point(220, 160), Qt::ControlModifier);
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_second});
    REQUIRE(editor.get_context().get_container() == board.m_group);
    click(tools, Point(420, 170), Qt::ControlModifier);
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector{board.m_rectangle});
    REQUIRE(editor.get_context().get_container().is_nil());
  }

  TEST_CASE("toggle") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    auto both = std::vector{board.m_group, board.m_rectangle};
    click(tools, Point(160, 160));
    click(tools, Point(420, 170), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == both);
    click(tools, Point(160, 160));
    REQUIRE(selection.get_nodes() == both);
    tools.press(make_event(
      Point(420, 170), Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier));
    REQUIRE(selection.get_nodes() == both);
    tools.release(make_event(
      Point(420, 170), Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier));
    REQUIRE(selection.get_nodes() == std::vector{board.m_group});
    click(tools, Point(420, 170), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == both);
    drag(tools, Point(420, 170), Point(440, 170), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == both);
    REQUIRE(get_bounds(document, board.m_group) == Rect(170, 150, 100, 40));
    REQUIRE(get_bounds(document, board.m_rectangle) ==
      Rect(420, 150, 100, 50));
  }

  TEST_CASE("selected_click") {
    auto document = Document();
    auto board = build_board(document);
    auto other = NodeId();
    {
      auto transaction = Transaction(document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(800, 100, 200, 200);
      other = transaction.append(NodeId(), make_header("Other"), artboard);
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1200, 800));
    auto& selection = editor.get_selection();
    selection.select(board.m_first);
    click(tools, Point(170, 170));
    REQUIRE(selection.get_nodes() == std::vector{board.m_first});
    drag(tools, Point(170, 170), Point(180, 170));
    REQUIRE(get_bounds(document, board.m_first) == Rect(160, 150, 40, 40));
    REQUIRE(get_bounds(document, board.m_second) == Rect(210, 150, 40, 40));
    auto artboards = std::vector{board.m_artboard, other};
    selection.select(artboards);
    drag(tools, Point(420, 170), Point(440, 170));
    REQUIRE(selection.get_nodes() == artboards);
    REQUIRE(document.get(board.m_artboard).get_artboard()->m_frame ==
      Rect(120, 100, 600, 400));
    REQUIRE(document.get(other).get_artboard()->m_frame ==
      Rect(820, 100, 200, 200));
    click(tools, Point(440, 170));
    REQUIRE(selection.get_nodes() == std::vector{board.m_rectangle});
    selection.select(std::vector{board.m_artboard, board.m_rectangle});
    click(tools, Point(180, 160));
    REQUIRE(selection.get_nodes() ==
      std::vector{board.m_artboard, board.m_rectangle});
  }

  TEST_CASE("title") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& titles = tools.get_context().get_titles().get_titles();
    REQUIRE(titles.size() == 1);
    REQUIRE(titles.front().m_artboard == board.m_artboard);
    REQUIRE(titles.front().m_text == "Board");
    REQUIRE(titles.front().m_bounds.m_x == 100);
    REQUIRE(titles.front().m_bounds.get_bottom() ==
      100 - ArtboardTitles::GAP);
    REQUIRE(titles.front().m_bounds.m_width > 0);
    click(tools, Point(102, 90));
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector{board.m_artboard});
    drag(tools, Point(102, 90), Point(152, 100));
    REQUIRE(document.get(board.m_artboard).get_artboard()->m_frame ==
      Rect(150, 110, 600, 400));
    REQUIRE(tools.get_context().get_titles().get_titles().front().m_bounds.
      m_x == 150);
  }

  TEST_CASE("hover") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& context = editor.get_context();
    hover(tools, Point(160, 160));
    REQUIRE(context.get_hover() == board.m_group);
    hover(tools, Point(300, 400));
    REQUIRE(context.get_hover().is_nil());
    hover(tools, Point(220, 160), Qt::ControlModifier);
    REQUIRE(context.get_hover() == board.m_second);
    tools.key_release(KeyEvent(Qt::Key_Control, Qt::NoModifier));
    REQUIRE(context.get_hover() == board.m_group);
    hover(tools, Point(102, 90));
    REQUIRE(context.get_hover() == board.m_artboard);
    hover(tools, Point(420, 320));
    REQUIRE(context.get_hover().is_nil());
    tools.leave();
    REQUIRE(context.get_hover().is_nil());
  }

  TEST_CASE("marquee") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    drag(tools, Point(120, 120), Point(230, 180));
    REQUIRE(selection.get_nodes() == std::vector{board.m_group});
    drag(tools, Point(600, 120), Point(450, 180), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() ==
      std::vector{board.m_group, board.m_rectangle});
    drag(tools, Point(380, 280), Point(460, 360));
    REQUIRE(selection.get_nodes() == std::vector{board.m_locked});
    drag(tools, Point(380, 420), Point(460, 480));
    REQUIRE(selection.is_empty());
    drag(tools, Point(50, 50), Point(380, 380));
    REQUIRE(selection.get_nodes() == std::vector{board.m_group});
    REQUIRE(editor.get_context().get_artboard() == board.m_artboard);
    drag(tools, Point(50, 50), Point(720, 520));
    REQUIRE(selection.get_nodes() ==
      std::vector{board.m_group, board.m_rectangle, board.m_locked});
    REQUIRE(editor.get_history().get_undo_count() == 0);
  }

  TEST_CASE("marquee_artboards") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto make_artboard = [&] (const Rect& frame) {
      auto artboard = Artboard();
      artboard.m_frame = frame;
      return transaction.append(NodeId(), make_header("Board"), artboard);
    };
    auto first = make_artboard(Rect(100, 100, 200, 200));
    auto child = add_rectangle(transaction, first, Rect(20, 20, 40, 40));
    auto second = make_artboard(Rect(400, 100, 200, 200));
    auto empty = make_artboard(Rect(100, 400, 100, 100));
    auto loose = add_rectangle(transaction, NodeId(), Rect(700, 150, 40, 40));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    drag(tools, Point(50, 50), Point(450, 350));
    REQUIRE(selection.get_nodes() == std::vector{first, second});
    drag(tools, Point(50, 380), Point(250, 550));
    REQUIRE(selection.get_nodes() == std::vector{empty});
    drag(tools, Point(50, 50), Point(350, 350));
    REQUIRE(selection.get_nodes() == std::vector{child});
    drag(tools, Point(110, 110), Point(800, 200));
    REQUIRE(selection.get_nodes() == std::vector{child, loose});
    drag(tools, Point(650, 50), Point(800, 250), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == std::vector{child});
    click(tools, Point(900, 700));
    REQUIRE(selection.is_empty());
    drag(tools, Point(50, 380), Point(250, 550));
    drag(tools, Point(50, 50), Point(350, 350), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == std::vector{first, empty});
    drag(tools, Point(50, 380), Point(250, 550), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == std::vector{first});
  }

  TEST_CASE("marquee_order") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto left = add_rectangle(transaction, NodeId(), Rect(100, 100, 40, 40));
    auto right = add_rectangle(transaction, NodeId(), Rect(300, 100, 40, 40));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    drag(tools, Point(90, 90), Point(350, 150));
    REQUIRE(selection.get_nodes() == std::vector{left, right});
    drag(tools, Point(350, 150), Point(90, 90));
    REQUIRE(selection.get_nodes() == std::vector{right, left});
    click(tools, Point(500, 500));
    click(tools, Point(320, 120));
    click(tools, Point(120, 120), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == std::vector{right, left});
    click(tools, Point(500, 500));
    click(tools, Point(120, 120));
    click(tools, Point(320, 120), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == std::vector{left, right});
  }

  TEST_CASE("move") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = SnapService();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& history = editor.get_history();
    drag(tools, Point(160, 160), Point(180.4, 170.6));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_group});
    REQUIRE(get_bounds(document, board.m_group) == Rect(170, 161, 100, 40));
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Move Object");
    tools.press(make_event(
      Point(180, 170), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(180, 170), Point(220, 175), Qt::ShiftModifier);
    tools.release(make_event(
      Point(220, 175), Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier));
    REQUIRE(get_bounds(document, board.m_group) == Rect(210, 161, 100, 40));
    REQUIRE(history.get_undo_count() == 2);
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    REQUIRE(get_bounds(document, board.m_group) == Rect(150, 150, 100, 40));
    drag(tools, Point(160, 160), Point(161, 161));
    REQUIRE(get_bounds(document, board.m_group) == Rect(150, 150, 100, 40));
    REQUIRE(history.get_undo_count() == 0);
  }

  TEST_CASE("multiple_move") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(make_scale(2, 2), 1, Size(2000, 1600));
    editor.get_selection().select(
      std::vector{board.m_group, board.m_rectangle});
    drag(tools, Point(440, 340), Point(460, 360));
    REQUIRE(editor.get_selection().get_size() == 2);
    REQUIRE(get_bounds(document, board.m_group) == Rect(160, 160, 100, 40));
    REQUIRE(get_bounds(document, board.m_rectangle) ==
      Rect(410, 160, 100, 50));
    REQUIRE(editor.get_history().get_undo_count() == 1);
  }

  TEST_CASE("resize") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& history = editor.get_history();
    editor.get_selection().select(board.m_rectangle);
    drag(tools, Point(500, 200), Point(550, 230));
    require_near(
      get_bounds(document, board.m_rectangle), Rect(400, 150, 150, 80));
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Resize");
    REQUIRE(editor.undo());
    drag(tools, Point(500, 200), Point(600, 210), Qt::ShiftModifier);
    require_near(
      get_bounds(document, board.m_rectangle), Rect(400, 150, 120, 60));
    REQUIRE(editor.undo());
    drag(tools, Point(500, 175), Point(520, 175), Qt::AltModifier);
    require_near(
      get_bounds(document, board.m_rectangle), Rect(380, 150, 140, 50));
    REQUIRE(editor.undo());
    drag(tools, Point(400, 150), Point(600, 300));
    require_near(
      get_bounds(document, board.m_rectangle), Rect(500, 200, 100, 100));
    REQUIRE(get_world_transform(
      document, board.m_rectangle).get_determinant() > 0);
    REQUIRE(editor.undo());
    tools.press(make_event(
      Point(500, 200), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(500, 200), Point(600, 210));
    require_near(
      get_bounds(document, board.m_rectangle), Rect(400, 150, 200, 60));
    tools.key_press(KeyEvent(Qt::Key_Shift, Qt::ShiftModifier));
    require_near(
      get_bounds(document, board.m_rectangle), Rect(400, 150, 120, 60));
    tools.release(make_event(
      Point(600, 210), Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier));
    REQUIRE(history.get_undo_count() == 1);
  }

  TEST_CASE("box_snapping") {
    auto document = Document();
    auto rectangle = NodeId();
    {
      auto transaction = Transaction(document);
      rectangle =
        add_rectangle(transaction, NodeId(), Rect(100, 100, 41, 40));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = WideningSnap();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(rectangle);
    drag(tools, Point(141, 120), Point(151, 120), Qt::AltModifier);
    REQUIRE(get_bounds(document, rectangle) == Rect(88, 100, 65, 40));
    REQUIRE(editor.undo());
    snap.m_sides.clear();
    drag(tools, Point(141, 120), Point(110, 120), Qt::AltModifier);
    REQUIRE(snap.m_sides.back() == SnapSide::CENTER);
    REQUIRE(get_bounds(document, rectangle) == Rect(108, 100, 25, 40));
    REQUIRE(editor.undo());
    {
      auto transaction = Transaction(document);
      auto header = document.get(rectangle).m_header;
      header.m_aspect_lock = Size(80, 40);
      transaction.replace_header(header);
      transaction.commit();
    }
    auto plain = SnapService();
    tools.get_context().set_snap_service(plain);
    drag(tools, Point(141, 140), Point(180, 180));
    REQUIRE(get_bounds(document, rectangle) == Rect(100, 100, 80, 40));
  }

  TEST_CASE("instance_locked_resize") {
    auto document = Document();
    auto board = build_board(document);
    auto instance = NodeId();
    {
      auto transaction = Transaction(document);
      auto master = transaction.insert_root(make_header("Tag"), Group());
      auto header = make_header("Box");
      header.m_aspect_lock = Size(40, 20);
      transaction.append(master, header, make_rectangle_shape(40, 20));
      auto component = Component();
      component.m_name = "Tag";
      component.m_master = master;
      auto id = transaction.add_component(component);
      instance = insert_instance(document, transaction, id, board.m_artboard,
        document.get_children(board.m_artboard).size(),
        make_translation(50, 200));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = SnapService();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto reference = document.get(instance).m_children.front();
    editor.get_selection().select(reference);
    editor.get_context().enclose(std::vector{reference});
    drag(tools, Point(190, 320), Point(270, 330));
    auto gradual = get_bounds(document, reference);
    REQUIRE(gradual.m_width == doctest::Approx(2 * gradual.m_height));
    REQUIRE(editor.undo());
    tools.press(make_event(
      Point(190, 320), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    tools.move(make_event(
      Point(270, 330), Qt::NoButton, Qt::LeftButton, Qt::NoModifier));
    tools.release(make_event(
      Point(270, 330), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(get_bounds(document, reference) == gradual);
  }

  TEST_CASE("instance_shift_resize") {
    auto document = Document();
    auto board = build_board(document);
    auto instance = NodeId();
    {
      auto transaction = Transaction(document);
      auto master = transaction.insert_root(make_header("Tag"), Group());
      auto header = make_header("Box");
      header.m_constraints.m_is_enabled = true;
      transaction.append(master, header, make_rectangle_shape(40, 20));
      auto component = Component();
      component.m_name = "Tag";
      component.m_master = master;
      auto id = transaction.add_component(component);
      instance = insert_instance(document, transaction, id, board.m_artboard,
        document.get_children(board.m_artboard).size(),
        make_translation(50, 200));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = SnapService();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto reference = document.get(instance).m_children.front();
    editor.get_selection().select(reference);
    editor.get_context().enclose(std::vector{reference});
    drag(tools, Point(190, 310), Point(270, 312), Qt::ShiftModifier);
    auto gradual = get_bounds(document, reference);
    REQUIRE(gradual.m_width == doctest::Approx(120));
    REQUIRE(editor.undo());
    tools.press(make_event(
      Point(190, 310), Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier));
    tools.move(make_event(
      Point(270, 312), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier));
    tools.release(make_event(
      Point(270, 312), Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier));
    REQUIRE(get_bounds(document, reference) == gradual);
  }

  TEST_CASE("clipped_click") {
    auto document = Document();
    auto board = build_board(document);
    auto clipped = NodeId();
    {
      auto transaction = Transaction(document);
      clipped = add_rectangle(
        transaction, board.m_artboard, Rect(550, 350, 200, 40));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    click(tools, Point(720, 470));
    REQUIRE(selection.is_empty());
    click(tools, Point(690, 470));
    REQUIRE(selection.get_nodes() == std::vector{clipped});
    click(tools, Point(720, 470));
    REQUIRE(selection.get_nodes() == std::vector{clipped});
    selection.select(board.m_rectangle);
    click(tools, Point(720, 470));
    REQUIRE(selection.get_nodes() == std::vector{clipped});
  }

  TEST_CASE("artboard_resize") {
    auto document = Document();
    auto board = build_board(document);
    auto loose = NodeId();
    {
      auto transaction = Transaction(document);
      loose = add_rectangle(transaction, NodeId(), Rect(720, 150, 40, 40));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = SnapService();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(board.m_artboard);
    tools.press(make_event(
      Point(700, 300), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(700, 300), Point(740, 300));
    REQUIRE(document.get(board.m_artboard).get_artboard()->m_frame ==
      Rect(100, 100, 640, 400));
    REQUIRE(document.get(loose).m_parent.is_nil());
    tools.release(make_event(
      Point(740, 300), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(document.get(loose).m_parent == board.m_artboard);
    REQUIRE(document.get(board.m_artboard).m_children.back() == loose);
    REQUIRE(get_bounds(document, loose) == Rect(720, 150, 40, 40));
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(editor.undo());
    REQUIRE(document.get(loose).m_parent.is_nil());
    REQUIRE(document.get(board.m_artboard).get_artboard()->m_frame ==
      Rect(100, 100, 600, 400));
  }

  TEST_CASE("rotate") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& history = editor.get_history();
    editor.get_selection().select(board.m_rectangle);
    hover(tools, Point(505, 145));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
    hover(tools, Point(501, 151));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::RESIZE);
    hover(tools, Point(450, 175));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    drag(tools, Point(505, 145), Point(480, 230));
    auto transform = get_world_transform(document, board.m_rectangle);
    REQUIRE(std::atan2(transform.m_b, transform.m_a) ==
      doctest::Approx(std::numbers::pi / 2));
    auto bounds = get_bounds(document, board.m_rectangle);
    REQUIRE(bounds.m_x == doctest::Approx(425));
    REQUIRE(bounds.m_y == doctest::Approx(125));
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Rotate");
    REQUIRE(document.get(board.m_rectangle).m_header.m_rotation == 90);
    REQUIRE(editor.undo());
    drag(tools, Point(505, 145), Point(420, 120));
    REQUIRE(document.get(board.m_rectangle).m_header.m_rotation == -90);
    REQUIRE(editor.undo());
    auto angle = 50 * std::numbers::pi / 180;
    auto start = Point(55, -30);
    auto end = Point(start.m_x * std::cos(angle) - start.m_y * std::sin(angle),
      start.m_x * std::sin(angle) + start.m_y * std::cos(angle));
    drag(tools, Point(505, 145), Point(450, 175) + end, Qt::ShiftModifier);
    transform = get_world_transform(document, board.m_rectangle);
    REQUIRE(std::atan2(transform.m_b, transform.m_a) ==
      doctest::Approx(std::numbers::pi / 4));
    REQUIRE(document.get(board.m_rectangle).m_header.m_rotation == 45);
  }

  TEST_CASE("rotate_stack_item") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    auto stack = transaction.append(
      NodeId(), make_header("Stack", make_translation(100, 100)), group);
    auto second = add_rectangle(transaction, stack, Rect(0, 50, 100, 30));
    auto first = add_rectangle(transaction, stack, Rect(0, 0, 100, 40));
    auto payload = *document.get(stack).get_group();
    payload.m_stack->m_spacing.emplace(first, 10);
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_context().enter(stack);
    editor.get_selection().select(first);
    auto rotate = [&] (int count) {
      hover(tools, Point(205, 95));
      REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
      tools.press(make_event(
        Point(205, 95), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
      for(auto i = 1; i <= count; ++i) {
        auto angle = std::numbers::pi / 2 * i / count;
        tools.move(make_event(make_rotation(angle, Point(150, 120)).map(
          Point(205, 95)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier));
      }
      tools.release(make_event(
        Point(175, 175), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
      REQUIRE(editor.get_history().get_undo_count() == 1);
    };
    rotate(1);
    auto bounds =
      std::pair(get_bounds(document, first), get_bounds(document, second));
    REQUIRE(editor.undo());
    rotate(9);
    REQUIRE(get_bounds(document, first) == bounds.first);
    REQUIRE(get_bounds(document, second) == bounds.second);
  }

  TEST_CASE("nudge") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& history = editor.get_history();
    REQUIRE(!tools.key_press(KeyEvent(Qt::Key_Right, Qt::NoModifier)));
    editor.get_selection().select(board.m_rectangle);
    type(tools, Qt::Key_Right);
    REQUIRE(get_bounds(document, board.m_rectangle).m_x == 401);
    type(tools, Qt::Key_Right, Qt::ShiftModifier);
    REQUIRE(get_bounds(document, board.m_rectangle).m_x == 411);
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Nudge Right");
    tools.key_press(KeyEvent(Qt::Key_Down, Qt::NoModifier));
    type(tools, Qt::Key_Down, Qt::NoModifier, true);
    type(tools, Qt::Key_Down, Qt::NoModifier, true);
    tools.key_release(KeyEvent(Qt::Key_Down, Qt::NoModifier));
    REQUIRE(get_bounds(document, board.m_rectangle).m_y == 153);
    REQUIRE(history.get_undo_count() == 2);
    REQUIRE(history.get_undo_label() == "Nudge Down");
    type(tools, Qt::Key_Down);
    REQUIRE(history.get_undo_count() == 2);
    type(tools, Qt::Key_Up);
    REQUIRE(history.get_undo_count() == 3);
    history.mark_clean();
    type(tools, Qt::Key_Up);
    REQUIRE(history.get_undo_count() == 4);
    REQUIRE(get_bounds(document, board.m_rectangle).m_y == 152);
    editor.get_selection().select(board.m_locked);
    REQUIRE(!tools.key_press(KeyEvent(Qt::Key_Up, Qt::NoModifier)));
  }

  TEST_CASE("large_nudge") {
    auto document = Document();
    auto board = build_board(document);
    auto edge = NodeId();
    {
      auto transaction = Transaction(document);
      auto artboard = *document.get(board.m_artboard).get_artboard();
      artboard.m_layout_grid = LayoutGrid();
      artboard.m_layout_grid->m_is_visible = true;
      artboard.m_layout_grid->m_square_size = Size(8, 8);
      transaction.replace_payload(board.m_artboard, artboard);
      edge = add_rectangle(transaction, NodeId(),
        Rect(CANVAS_BOUNDS.get_right() - 12, 0, 10, 10));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(board.m_rectangle);
    type(tools, Qt::Key_Right, Qt::ShiftModifier);
    REQUIRE(get_bounds(document, board.m_rectangle).m_x == 404);
    type(tools, Qt::Key_Right, Qt::ShiftModifier);
    REQUIRE(get_bounds(document, board.m_rectangle).m_x == 412);
    type(tools, Qt::Key_Left, Qt::ShiftModifier);
    REQUIRE(get_bounds(document, board.m_rectangle).m_x == 404);
    type(tools, Qt::Key_Up, Qt::ShiftModifier);
    REQUIRE(get_bounds(document, board.m_rectangle).m_y == 148);
    editor.get_selection().select(edge);
    type(tools, Qt::Key_Right, Qt::ShiftModifier);
    REQUIRE(get_bounds(document, edge).get_right() ==
      CANVAS_BOUNDS.get_right());
    type(tools, Qt::Key_Right);
    REQUIRE(get_bounds(document, edge).get_right() ==
      CANVAS_BOUNDS.get_right());
  }

  TEST_CASE("resize_nudge") {
    auto document = Document();
    auto board = build_board(document);
    auto turned = NodeId();
    auto locked = NodeId();
    auto label = NodeId();
    {
      auto transaction = Transaction(document);
      turned = transaction.append(board.m_artboard, make_header("Turned",
        make_translation(150, 300) * make_rotation(std::numbers::pi / 2)),
        make_rectangle_shape(60, 20));
      auto header = make_header("Locked", make_translation(250, 300));
      header.m_aspect_lock = Size(2, 1);
      locked = transaction.append(
        board.m_artboard, header, make_rectangle_shape(40, 20));
      auto text = make_text(u"Label");
      text.m_frame = PositionedFrame();
      label = transaction.append(board.m_artboard,
        make_header("Label", make_translation(350, 300)), text);
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& history = editor.get_history();
    editor.get_selection().select(board.m_rectangle);
    type(tools, Qt::Key_Right, Qt::AltModifier);
    type(tools, Qt::Key_Right, Qt::AltModifier);
    require_near(get_bounds(document, board.m_rectangle),
      Rect(400, 150, 102, 50));
    REQUIRE(history.get_undo_label() == "Resize Nudge Right");
    REQUIRE(history.get_undo_count() == 1);
    type(tools, Qt::Key_Down, Qt::AltModifier);
    require_near(get_bounds(document, board.m_rectangle),
      Rect(400, 150, 102, 51));
    REQUIRE(history.get_undo_label() == "Resize Nudge Down");
    REQUIRE(history.get_undo_count() == 2);
    type(tools, Qt::Key_Left, Qt::AltModifier | Qt::ShiftModifier);
    require_near(get_bounds(document, board.m_rectangle),
      Rect(400, 150, 92, 51));
    REQUIRE(history.get_undo_label() == "Resize Nudge Left");
    type(tools, Qt::Key_Up, Qt::AltModifier);
    require_near(get_bounds(document, board.m_rectangle),
      Rect(400, 150, 92, 50));
    REQUIRE(history.get_undo_label() == "Resize Nudge Up");
    type(tools, Qt::Key_Left, Qt::AltModifier);
    require_near(get_bounds(document, board.m_rectangle),
      Rect(400, 150, 91, 50));
    type(tools, Qt::Key_Right, Qt::AltModifier | Qt::ShiftModifier);
    require_near(get_bounds(document, board.m_rectangle),
      Rect(400, 150, 101, 50));
    type(tools, Qt::Key_Right, Qt::ControlModifier);
    require_near(get_bounds(document, board.m_rectangle),
      Rect(401, 150, 101, 50));
    REQUIRE(history.get_undo_label() == "Nudge Right");
    editor.get_selection().select(turned);
    auto before = get_bounds(document, turned);
    type(tools, Qt::Key_Right, Qt::AltModifier);
    auto after = get_bounds(document, turned);
    REQUIRE(after.m_width == doctest::Approx(before.m_width + 1));
    REQUIRE(after.m_height == doctest::Approx(before.m_height));
    editor.get_selection().select(locked);
    type(tools, Qt::Key_Right, Qt::AltModifier | Qt::ShiftModifier);
    require_near(get_bounds(document, locked), Rect(350, 400, 50, 25));
    editor.get_selection().select(label);
    auto count = history.get_undo_count();
    before = get_bounds(document, label);
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Right, Qt::AltModifier)));
    REQUIRE(get_bounds(document, label) == before);
    REQUIRE(history.get_undo_count() == count);
  }

  TEST_CASE("cancel") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    tools.press(make_event(
      Point(160, 160), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(160, 160), Point(200, 200));
    REQUIRE(tools.is_busy());
    REQUIRE(get_bounds(document, board.m_group) == Rect(190, 190, 100, 40));
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(!tools.is_busy());
    REQUIRE(get_bounds(document, board.m_group) == Rect(150, 150, 100, 40));
    REQUIRE(editor.get_history().get_undo_count() == 0);
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_group});
    tools.release(make_event(
      Point(200, 200), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(get_bounds(document, board.m_group) == Rect(150, 150, 100, 40));
  }

  TEST_CASE("select_through") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 400, 300);
    auto board =
      transaction.append(NodeId(), make_header("Board"), artboard);
    auto lower = transaction.append(board, make_header("Lower",
      make_translation(100, 100)), make_rectangle_shape(50, 50));
    auto upper = transaction.append(board, make_header("Upper",
      make_translation(120, 120)), make_rectangle_shape(50, 50));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    click(tools, Point(130, 130));
    REQUIRE(selection.get_nodes() == std::vector{upper});
    tools.move(make_event(
      Point(130, 130), Qt::NoButton, Qt::NoButton, Qt::ControlModifier));
    REQUIRE(editor.get_context().get_hover() == lower);
    click(tools, Point(130, 130), Qt::ControlModifier);
    REQUIRE(selection.get_nodes() == std::vector{lower});
    click(tools, Point(130, 130), Qt::ControlModifier);
    REQUIRE(selection.get_nodes() == std::vector{upper});
    click(tools, Point(160, 160), Qt::ControlModifier);
    REQUIRE(selection.get_nodes() == std::vector{upper});
  }

  TEST_CASE("corner_radius") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto get_radii = [&] {
      return std::get<RectangleShape>(
        document.get(board.m_rectangle).get_shape()->m_geometry).m_radii;
    };
    click(tools, Point(420, 170));
    drag(tools, Point(414, 164), Point(424, 170));
    REQUIRE(get_radii() == CornerRadii(24, 24, 24, 24));
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(editor.get_history().get_undo_label() == "Corner Radius");
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector{board.m_rectangle});
    drag(tools, Point(476, 176), Point(473, 175), Qt::AltModifier);
    REQUIRE(get_radii() == CornerRadii(24, 24, 26, 24));
    REQUIRE(editor.get_history().get_undo_count() == 2);
    drag(tools, Point(424, 174), Point(300, 100));
    REQUIRE(get_radii() == CornerRadii(0, 0, 0, 0));
    drag(tools, Point(414, 164), Point(600, 400));
    REQUIRE(get_radii() == CornerRadii(25, 25, 25, 25));
    tools.press(make_event(
      Point(425, 175), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(425, 175), Point(415, 165));
    REQUIRE(get_radii() == CornerRadii(15, 15, 15, 15));
    auto overlay = tools.draw();
    REQUIRE(overlay.m_shapes.size() == 2);
    REQUIRE(overlay.m_shapes[0].m_center == Point(414.5, 164.5));
    REQUIRE(overlay.m_shapes[0].m_fill == make_color(38, 128, 235));
    REQUIRE(overlay.m_shapes[1].m_fill == make_color(255, 255, 255));
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(get_radii() == CornerRadii(25, 25, 25, 25));
    drag(tools, Point(425, 175), Point(415, 185));
    REQUIRE(get_radii() == CornerRadii(15, 15, 15, 15));
    REQUIRE(editor.execute(std::make_unique<SetCornerRadiusCommand>(
      std::vector{board.m_rectangle}, 40)));
    drag(tools, Point(425, 175), Point(420, 170), Qt::AltModifier);
    REQUIRE(get_radii() == CornerRadii(20, 25, 25, 25));
    REQUIRE(editor.execute(std::make_unique<SetCornerRadiusCommand>(
      std::vector{board.m_rectangle}, 0)));
    drag(tools, Point(414, 164), Point(460, 210), Qt::AltModifier);
    REQUIRE(get_radii() == CornerRadii(50, 0, 0, 0));
    auto count_dots = [&] {
      return std::ranges::count(
        tools.draw().m_shapes, 1.5, &OverlayShape::m_radius);
    };
    REQUIRE(count_dots() == 3);
    REQUIRE(editor.execute(std::make_unique<SetCornerRadiusCommand>(
      std::vector{board.m_rectangle}, CornerRadii(40, 0, 0, 0))));
    REQUIRE(count_dots() == 4);
    editor.get_selection().select(board.m_locked);
    REQUIRE(get_handle_centers(tools.draw()).empty());
  }

  TEST_CASE("corner_radius_overlap") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto small = add_rectangle(transaction, NodeId(), Rect(100, 100, 50, 20));
    transaction.commit();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    editor.get_selection().select(small);
    auto count = [&] (double zoom) {
      tools.set_view(Matrix(zoom, 0, 0, zoom, 0, 0), 1, Size(1000, 800));
      hover(tools, Point(125, 110) * zoom);
      return std::ranges::count(
        tools.draw().m_shapes, 1.5, &OverlayShape::m_radius);
    };
    REQUIRE(count(1) == 0);
    for(auto zoom : {1.45, 1.55, 1.65, 1.675714, 1.69}) {
      CAPTURE(zoom);
      REQUIRE(count(zoom) == 2);
    }
    REQUIRE(count(2) == 4);
  }

  TEST_CASE("polygon_handles") {
    auto document = Document();
    auto add_polygon = [&] (int count, double side, Point origin) {
      auto transaction = Transaction(document);
      auto shape = Shape();
      shape.m_geometry = PolygonShape(count, Size(side, side));
      auto id = transaction.append(NodeId(),
        make_header("Polygon", make_translation(origin.m_x, origin.m_y)),
        shape);
      transaction.commit();
      document.clear_history();
      return id;
    };
    auto triangle = add_polygon(3, 200, Point(100, 100));
    auto small = add_polygon(3, 30, Point(500, 100));
    auto pentagon = add_polygon(5, 200, Point(600, 300));
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto get_polygon = [&] (const NodeId& id) {
      return std::get<PolygonShape>(document.get(id).get_shape()->m_geometry);
    };
    auto is_star = [] (const OverlayShape& shape) {
      return shape.m_radius == SelectionHandles::STAR_RATIO_HANDLE_RADIUS &&
        shape.m_stroke_width == 1.5;
    };
    auto count_stars = [&] (const CanvasOverlay& overlay) {
      return std::count_if(
        overlay.m_shapes.begin(), overlay.m_shapes.end(), is_star);
    };
    auto find_radius = [&] (const CanvasOverlay& overlay) {
      return std::count_if(overlay.m_shapes.begin(), overlay.m_shapes.end(),
        [] (const auto& shape) {
          return shape.m_radius == HandleLayout::HANDLE_OUTER_RADIUS &&
            std::abs(shape.m_center.m_x - 200) < 0.5 &&
            std::abs(shape.m_center.m_y - 119.8) < 0.5;
        });
    };
    editor.get_selection().select(triangle);
    hover(tools, Point(200, 250));
    auto overlay = tools.draw();
    REQUIRE(count_stars(overlay) == 1);
    REQUIRE(find_radius(overlay) == 1);
    hover(tools, Point(250, 200));
    REQUIRE(tools.get_cursor() == ToolCursor(CursorKind::STAR_RATIO));
    hover(tools, Point(320, 250));
    REQUIRE(count_stars(tools.draw()) == 0);
    drag(tools, Point(250, 200), Point(223.5, 217.67));
    REQUIRE(get_polygon(triangle).m_star_ratio == 47);
    REQUIRE(editor.get_history().get_undo_label() == "Star Ratio");
    REQUIRE(editor.undo());
    drag(tools, Point(250, 200), Point(223.5, 217.67), Qt::ShiftModifier);
    REQUIRE(get_polygon(triangle).m_star_ratio == 50);
    REQUIRE(editor.undo());
    drag(tools, Point(250, 200), Point(0, 400));
    REQUIRE(get_polygon(triangle).m_star_ratio == 1);
    REQUIRE(editor.undo());
    drag(tools, Point(200, 120), Point(200, 140));
    REQUIRE(get_polygon(triangle).m_corner_radius == 18);
    REQUIRE(editor.get_history().get_undo_label() == "Corner Radius");
    REQUIRE(editor.get_history().get_undo_count() == 1);
    drag(tools, Point(200, 140), Point(200, 600));
    REQUIRE(get_polygon(triangle).m_corner_radius == 62);
    editor.get_selection().select(small);
    hover(tools, Point(515, 120));
    overlay = tools.draw();
    REQUIRE(count_stars(overlay) == 0);
    editor.get_selection().select(pentagon);
    hover(tools, Point(700, 420));
    auto start = Point(0, 0);
    for(auto& shape : tools.draw().m_shapes) {
      if(is_star(shape)) {
        start = shape.m_center;
      }
    }
    REQUIRE(start != Point(0, 0));
    auto center = Point(700, 300 + 200 * 0.5527864);
    drag(tools, start, center + (start - center) * 0.46);
    REQUIRE(get_polygon(pentagon).m_star_ratio ==
      doctest::Approx(47.2135955));
  }

  TEST_CASE("unchanged_cancel") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(board.m_rectangle);
    drag(tools, Point(450, 175), Point(460, 175));
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(get_bounds(document, board.m_rectangle).m_x == 410);
    tools.press(make_event(
      Point(424, 164), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(424, 164), Point(380, 120));
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(get_bounds(document, board.m_rectangle).m_x == 410);
  }

  TEST_CASE("copy_drag") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(board.m_rectangle);
    drag(tools, Point(450, 175), Point(470, 185), Qt::AltModifier);
    auto& nodes = editor.get_selection().get_nodes();
    REQUIRE(nodes.size() == 1);
    auto copy = nodes.front();
    REQUIRE(copy != board.m_rectangle);
    REQUIRE(get_bounds(document, copy) == Rect(420, 160, 100, 50));
    REQUIRE(get_bounds(document, board.m_rectangle) ==
      Rect(400, 150, 100, 50));
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(editor.undo());
    REQUIRE(!document.find(copy));
    tools.press(make_event(
      Point(450, 175), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(450, 175), Point(460, 175));
    REQUIRE(get_bounds(document, board.m_rectangle) ==
      Rect(410, 150, 100, 50));
    tools.key_press(KeyEvent(Qt::Key_Alt, Qt::AltModifier));
    REQUIRE(get_bounds(document, board.m_rectangle) ==
      Rect(400, 150, 100, 50));
    drag_to(tools, Point(460, 175), Point(480, 185), Qt::AltModifier);
    tools.release(make_event(
      Point(480, 185), Qt::LeftButton, Qt::NoButton, Qt::AltModifier));
    REQUIRE(nodes.size() == 1);
    copy = nodes.front();
    REQUIRE(copy != board.m_rectangle);
    REQUIRE(get_bounds(document, copy) == Rect(430, 160, 100, 50));
    REQUIRE(get_bounds(document, board.m_rectangle) ==
      Rect(400, 150, 100, 50));
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(editor.undo());
    REQUIRE(!document.find(copy));
    tools.press(make_event(
      Point(450, 175), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(450, 175), Point(470, 185), Qt::AltModifier);
    REQUIRE(nodes.front() != board.m_rectangle);
    copy = nodes.front();
    drag_to(tools, Point(470, 185), Point(480, 175));
    REQUIRE(!document.find(copy));
    REQUIRE(nodes == std::vector{board.m_rectangle});
    REQUIRE(get_bounds(document, board.m_rectangle) ==
      Rect(430, 150, 100, 50));
    drag_to(tools, Point(480, 175), Point(490, 175), Qt::AltModifier);
    tools.release(make_event(
      Point(490, 175), Qt::LeftButton, Qt::NoButton, Qt::AltModifier));
    REQUIRE(nodes.front() != board.m_rectangle);
    REQUIRE(get_bounds(document, nodes.front()) == Rect(440, 150, 100, 50));
    REQUIRE(get_bounds(document, board.m_rectangle) ==
      Rect(400, 150, 100, 50));
    REQUIRE(editor.get_history().get_undo_count() == 1);
  }

  TEST_CASE("copy_drag_kept_interior") {
    auto document = Document();
    auto board = build_board(document);
    auto outline = make_rectangle(Rect(0, 0, 100, 50));
    auto badge = NodeId();
    {
      auto transaction = Transaction(document);
      badge = transaction.append(board.m_artboard,
        make_header("Badge", make_translation(50, 300)), Group());
      auto compound = Shape();
      compound.m_geometry =
        CompoundShape(CompoundOperation::UNION, Shared(outline));
      compound.m_style.m_fill = SolidFill(Color(255, 0, 0));
      auto shape =
        transaction.append(badge, make_header("Union"), compound);
      transaction.append(
        shape, make_header("Left"), make_rectangle_shape(50, 50));
      transaction.append(shape, make_header("Right", make_translation(40, 0)),
        make_rectangle_shape(50, 50));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(badge);
    drag(tools, Point(160, 410), Point(180, 420), Qt::AltModifier);
    auto copy = editor.get_selection().get_nodes().front();
    REQUIRE(copy != badge);
    auto& shape = document.get(document.get(copy).m_children.front());
    REQUIRE(*std::get<CompoundShape>(
      shape.get_shape()->m_geometry).m_path == outline);
  }

  TEST_CASE("copy_drag_instance") {
    auto document = Document();
    auto board = build_board(document);
    auto instance = NodeId();
    {
      auto transaction = Transaction(document);
      auto master = transaction.insert_root(make_header("Button"), Group());
      transaction.append(
        master, make_header("Fill"), make_rectangle_shape(20, 10));
      auto component = Component();
      component.m_name = "Button";
      component.m_master = master;
      auto id = transaction.add_component(component);
      instance = insert_instance(document, transaction, id, board.m_artboard,
        document.get_children(board.m_artboard).size(),
        make_translation(50, 200));
      transaction.commit();
      document.clear_history();
    }
    auto reference = document.get(instance).m_children.front();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(instance);
    drag(tools, Point(160, 305), Point(180, 315), Qt::AltModifier);
    REQUIRE(editor.get_selection().get_nodes().front() != instance);
    REQUIRE(document.get(instance).m_children == std::vector{reference});
    REQUIRE(document.get(reference).get_reference());
    REQUIRE(editor.undo());
    REQUIRE(document.get(reference).get_reference());
  }

  TEST_CASE("drag_off_artboard") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& history = editor.get_history();
    auto& context = editor.get_context();
    editor.get_selection().select(board.m_rectangle);
    REQUIRE(context.get_artboard() == board.m_artboard);
    tools.press(make_event(
      Point(450, 175), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(450, 175), Point(850, 175));
    REQUIRE(document.get(board.m_rectangle).m_parent == board.m_artboard);
    tools.release(make_event(
      Point(850, 175), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(document.get(board.m_rectangle).m_parent.is_nil());
    REQUIRE(document.get_canvas().back() == board.m_rectangle);
    REQUIRE(get_bounds(document, board.m_rectangle) ==
      Rect(800, 150, 100, 50));
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Move Object");
    REQUIRE(context.get_artboard().is_nil());
    REQUIRE(editor.undo());
    REQUIRE(document.get(board.m_rectangle).m_parent == board.m_artboard);
    drag(tools, Point(450, 175), Point(740, 175));
    REQUIRE(get_bounds(document, board.m_rectangle).m_x == 690);
    REQUIRE(document.get(board.m_rectangle).m_parent == board.m_artboard);
    type(tools, Qt::Key_Right, Qt::ShiftModifier);
    REQUIRE(document.get(board.m_rectangle).m_parent.is_nil());
    REQUIRE(history.get_undo_label() == "Nudge Right");
    REQUIRE(context.get_artboard().is_nil());
    type(tools, Qt::Key_Left);
    REQUIRE(document.get(board.m_rectangle).m_parent == board.m_artboard);
    REQUIRE(document.get(board.m_artboard).m_children.back() ==
      board.m_rectangle);
    REQUIRE(context.get_artboard() == board.m_artboard);
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    REQUIRE(document.get(board.m_rectangle).m_parent == board.m_artboard);
    REQUIRE(get_bounds(document, board.m_rectangle).m_x == 690);
    drag(tools, Point(740, 175), Point(900, 175), Qt::AltModifier);
    auto copy = editor.get_selection().get_primary();
    REQUIRE(copy != board.m_rectangle);
    REQUIRE(document.get(copy).m_parent.is_nil());
    REQUIRE(document.get(board.m_rectangle).m_parent == board.m_artboard);
    REQUIRE(history.get_undo_label() == "Move Object");
  }

  TEST_CASE("flip") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(board.m_rectangle);
    tools.press(make_event(
      Point(500, 175), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(500, 175), Point(350, 175));
    require_near(
      get_bounds(document, board.m_rectangle), Rect(350, 150, 50, 50));
    drag_to(tools, Point(350, 175), Point(450, 175));
    require_near(
      get_bounds(document, board.m_rectangle), Rect(400, 150, 50, 50));
    tools.release(make_event(
      Point(450, 175), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(get_world_transform(
      document, board.m_rectangle).get_determinant() > 0);
  }

  TEST_CASE("locked") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = SnapService();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    click(tools, Point(420, 320));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_locked});
    drag(tools, Point(450, 350), Point(480, 380));
    REQUIRE(get_bounds(document, board.m_locked) == Rect(400, 300, 50, 50));
    REQUIRE(editor.get_history().get_undo_count() == 0);
    REQUIRE(editor.get_selection().is_empty());
    drag(tools, Point(420, 320), Point(480, 140));
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector{board.m_rectangle});
    drag(tools, Point(420, 320), Point(480, 380), Qt::AltModifier);
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_locked});
    REQUIRE(editor.get_history().get_undo_count() == 0);
    click(tools, Point(420, 320));
    hover(tools, Point(451, 351));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    auto overlay = tools.draw();
    auto grey = make_color(162, 162, 162);
    auto handles = std::size_t(0);
    auto badges = std::vector<Point>();
    for(auto& shape : overlay.m_shapes) {
      if(shape.m_radius == SelectionHandles::LOCKED_HANDLE_RADIUS) {
        REQUIRE(shape.m_fill == grey);
        REQUIRE(shape.m_stroke == make_color(255, 255, 255));
        ++handles;
      } else if(shape.m_radius == SelectionHandles::LOCK_BADGE_RADIUS) {
        REQUIRE(shape.m_fill == grey);
        badges.push_back(shape.m_center);
      } else if(shape.m_radius == 0) {
        REQUIRE(shape.m_fill == grey);
      }
    }
    REQUIRE(handles == 8);
    REQUIRE(badges == std::vector{Point(400, 300)});
    REQUIRE(overlay.m_images.size() == 1);
    tools.double_click(make_event(
      Point(420, 320), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board.m_locked});
    click(tools, Point(450, 175));
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector{board.m_rectangle});
    REQUIRE(tools.get_context().get_hit_tester().hit(
      Point(420, 320), 0) == board.m_artboard);
    editor.get_selection().select(board.m_locked);
    tools.press(make_event(
      Point(405, 305), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    tools.release(make_event(
      Point(430, 330), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(document.get(board.m_locked).m_header.m_is_locked);
    click(tools, Point(405, 305));
    REQUIRE(!document.get(board.m_locked).m_header.m_is_locked);
    REQUIRE(editor.get_history().get_undo_label() == "Unlock");
    REQUIRE(editor.get_selection().get_nodes() ==
      std::vector{board.m_locked});
  }

  TEST_CASE("hover_colors") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = SnapService();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto count = [&] (Color color) {
      auto overlay = tools.draw();
      return std::count_if(overlay.m_shapes.begin(), overlay.m_shapes.end(),
        [&] (const auto& shape) {
          return shape.m_fill == color;
        });
    };
    auto inner = make_color(38, 128, 235, 0.36);
    auto grey = make_color(162, 162, 162);
    hover(tools, Point(160, 160));
    REQUIRE(editor.get_context().get_hover() == board.m_group);
    REQUIRE(count(inner) == 4);
    editor.get_selection().select(board.m_group);
    hover(tools, Point(161, 160));
    REQUIRE(count(inner) == 4);
    hover(tools, Point(161, 160), Qt::ControlModifier);
    REQUIRE(count(inner) == 0);
    hover(tools, Point(420, 320));
    REQUIRE(editor.get_context().get_hover().is_nil());
    REQUIRE(count(grey) == 4);
    hover(tools, Point(450, 175));
    REQUIRE(count(grey) == 0);
    REQUIRE(count(inner) == 0);
    {
      auto transaction = Transaction(document);
      auto header = document.get(board.m_group).m_header;
      header.m_is_locked = true;
      transaction.replace_header(header);
      transaction.commit();
    }
    editor.get_selection().clear();
    hover(tools, Point(160, 160));
    REQUIRE(count(grey) == 8);
    REQUIRE(count(inner) == 0);
  }

  TEST_CASE("hover_outline") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto ellipse = transaction.append(NodeId(),
      make_header("Ellipse", make_translation(100, 100)),
      Shape(EllipseShape(Point(50, 25), 50, 25), make_default_style()));
    transaction.commit();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = SnapService();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    hover(tools, Point(150, 125));
    REQUIRE(editor.get_context().get_hover() == ellipse);
    auto overlay = tools.draw();
    REQUIRE(overlay.m_shapes.size() > 16);
    for(auto& shape : overlay.m_shapes) {
      auto offset = shape.m_center - Point(150, 125);
      auto value = (offset.m_x * offset.m_x) / (50 * 50) +
        (offset.m_y * offset.m_y) / (25 * 25);
      REQUIRE(value == doctest::Approx(1).epsilon(0.05));
    }
  }

  TEST_CASE("overlay") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = SnapService();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto overlay = tools.draw();
    REQUIRE(overlay.m_shapes.empty());
    REQUIRE(overlay.m_images.size() == 1);
    auto top = 100 - ArtboardTitles::GAP - ArtboardTitles::HEIGHT;
    require_near(tools.get_context().get_titles().get_titles().front().
      m_bounds.get_top_left(), Point(100, top));
    REQUIRE(overlay.m_images.front().m_position.m_x < 100);
    REQUIRE(overlay.m_images.front().m_position.m_y == doctest::Approx(top));
    editor.get_selection().select(board.m_rectangle);
    overlay = tools.draw();
    auto centers = get_handle_centers(overlay);
    REQUIRE(centers.size() == 12);
    require_near(centers[0], Point(400.5, 150.5));
    require_near(centers[1], Point(450, 150.5));
    require_near(centers[4], Point(499.5, 199.5));
    require_near(centers[8], Point(413.5, 163.5));
    require_near(centers[10], Point(486.5, 186.5));
    REQUIRE(overlay.m_shapes.size() == 20);
    require_sizes(overlay);
    tools.set_view(make_translation(10, 0) * make_scale(2, 2), 2,
      Size(2000, 1600));
    overlay = tools.draw();
    centers = get_handle_centers(overlay);
    require_near(centers[0], Point(810.5, 300.5));
    require_near(centers[4], Point(1009.5, 399.5));
    require_near(centers[8], Point(823.5, 313.5));
    require_near(tools.get_context().get_titles().get_titles().front().
      m_bounds.get_top_left(),
      Point(210, 200 - ArtboardTitles::GAP - ArtboardTitles::HEIGHT));
    REQUIRE(overlay.m_images.front().m_position.m_x < 210);
    REQUIRE(overlay.m_images.front().m_image->height() ==
      2 * ArtboardTitles::HEIGHT);
    require_sizes(overlay);
    tools.set_view(make_scale(0.1, 0.1), 1, Size(100, 80));
    overlay = tools.draw();
    REQUIRE(get_handle_centers(overlay).size() == 3);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    hover(tools, Point(160, 160));
    overlay = tools.draw();
    REQUIRE(overlay.m_shapes.size() == 28);
    tools.press(make_event(
      Point(160, 160), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(160, 160), Point(170, 160));
    overlay = tools.draw();
    REQUIRE(overlay.m_shapes.empty());
    tools.release(make_event(
      Point(170, 160), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    tools.press(make_event(
      Point(650, 450), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(650, 450), Point(600, 420));
    overlay = tools.draw();
    REQUIRE(overlay.m_shapes.size() == 1);
    require_near(overlay.m_shapes.front().m_center, Point(625, 435));
    REQUIRE(overlay.m_shapes.front().m_size == Size(50, 30));
  }

  TEST_CASE("stack_drag") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    auto stack = transaction.append(
      NodeId(), make_header("Stack", make_translation(100, 100)), group);
    auto last = add_rectangle(transaction, stack, Rect(0, 90, 100, 20));
    auto middle = add_rectangle(transaction, stack, Rect(0, 50, 100, 30));
    auto first = add_rectangle(transaction, stack, Rect(0, 0, 100, 40));
    auto payload = *document.get(stack).get_group();
    payload.m_stack->m_spacing.emplace(first, 10);
    payload.m_stack->m_spacing.emplace(middle, 10);
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_context().enter(stack);
    click(tools, Point(150, 120));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{first});
    tools.press(make_event(
      Point(150, 120), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(150, 120), Point(150, 190));
    REQUIRE(get_bounds(document, middle).m_y == 100);
    REQUIRE(get_bounds(document, first).m_y == 170);
    REQUIRE(tools.get_context().get_floating() == std::vector{first});
    tools.release(make_event(
      Point(150, 190), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(tools.get_context().get_floating().empty());
    REQUIRE(document.get(stack).m_children ==
      std::vector{last, first, middle});
    REQUIRE(get_bounds(document, first).m_y == 140);
    REQUIRE(get_bounds(document, last).m_y == 190);
    REQUIRE(editor.get_history().get_undo_count() == 1);
    editor.undo();
    REQUIRE(get_bounds(document, first).m_y == 100);
  }

  TEST_CASE("stack_drag_copy_in_place") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    auto stack = transaction.append(
      NodeId(), make_header("Stack", make_translation(100, 100)), group);
    auto last = add_rectangle(transaction, stack, Rect(0, 90, 100, 20));
    auto middle = add_rectangle(transaction, stack, Rect(0, 50, 100, 30));
    auto first = add_rectangle(transaction, stack, Rect(0, 0, 100, 40));
    auto payload = *document.get(stack).get_group();
    payload.m_stack->m_spacing.emplace(first, 10);
    payload.m_stack->m_spacing.emplace(middle, 10);
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.execute(std::make_unique<TranslateCommand>(
      std::vector{last}, Point(5, 0), "Nudge Right"));
    editor.get_history().seal();
    editor.get_context().enter(stack);
    editor.get_selection().select(first);
    tools.press(make_event(
      Point(150, 120), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    tools.move(make_event(
      Point(150, 125), Qt::NoButton, Qt::LeftButton, Qt::NoModifier));
    tools.move(make_event(
      Point(150, 126), Qt::NoButton, Qt::LeftButton, Qt::AltModifier));
    tools.release(make_event(
      Point(150, 126), Qt::LeftButton, Qt::NoButton, Qt::AltModifier));
    REQUIRE(get_bounds(document, last).m_x == 105);
    REQUIRE(editor.get_history().get_undo_count() == 2);
    REQUIRE(document.get(stack).m_children.size() == 4);
  }

  TEST_CASE("stack_drag_off_artboard") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 600, 400);
    auto board =
      transaction.append(NodeId(), make_header("Board"), artboard);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    auto stack = transaction.append(
      board, make_header("Stack", make_translation(100, 100)), group);
    auto last = add_rectangle(transaction, stack, Rect(0, 90, 100, 20));
    auto middle = add_rectangle(transaction, stack, Rect(0, 50, 100, 30));
    auto first = add_rectangle(transaction, stack, Rect(0, 0, 100, 40));
    auto payload = *document.get(stack).get_group();
    payload.m_stack->m_spacing.emplace(first, 10);
    payload.m_stack->m_spacing.emplace(middle, 10);
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_context().enter(stack);
    click(tools, Point(150, 120));
    REQUIRE(editor.get_selection().get_nodes() == std::vector{first});
    drag(tools, Point(150, 120), Point(900, 120));
    REQUIRE(document.get(stack).m_parent == board);
    REQUIRE(document.get(first).m_parent == stack);
    REQUIRE(document.get(stack).m_children ==
      std::vector{last, middle, first});
    REQUIRE(get_bounds(document, first) == Rect(100, 100, 100, 40));
    REQUIRE(editor.get_history().get_undo_count() == 0);
  }

  TEST_CASE("stack_nudge") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::HORIZONTAL);
    auto stack = transaction.append(
      NodeId(), make_header("Stack", make_translation(100, 100)), group);
    auto last = add_rectangle(transaction, stack, Rect(50, 0, 40, 30));
    auto first = add_rectangle(transaction, stack, Rect(0, 0, 40, 30));
    auto payload = *document.get(stack).get_group();
    payload.m_stack->m_spacing.emplace(first, 10);
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(first);
    for(auto key : {Qt::Key_Left, Qt::Key_Right}) {
      for(auto modifiers : {Qt::NoModifier, Qt::ShiftModifier}) {
        REQUIRE(tools.key_press(KeyEvent(key, modifiers)));
        tools.key_release(KeyEvent(key, modifiers));
      }
    }
    REQUIRE(document.get(stack).m_children == std::vector{last, first});
    REQUIRE(get_bounds(document, first) == Rect(100, 100, 40, 30));
    REQUIRE(editor.get_history().get_undo_count() == 0);
    type(tools, Qt::Key_Down);
    REQUIRE(get_bounds(document, first) == Rect(100, 101, 40, 30));
    type(tools, Qt::Key_Up, Qt::ShiftModifier);
    REQUIRE(get_bounds(document, first) == Rect(100, 91, 40, 30));
    REQUIRE(get_bounds(document, last) == Rect(150, 100, 40, 30));
    REQUIRE(editor.get_history().get_undo_count() == 2);
    editor.get_selection().select(std::vector{first, last});
    type(tools, Qt::Key_Right);
    REQUIRE(get_bounds(document, first).m_x == 100);
    REQUIRE(get_bounds(document, last).m_x == 150);
  }

  TEST_CASE("responsive_resize") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& history = editor.get_history();
    editor.get_selection().select(board.m_group);
    drag(tools, Point(250, 170), Point(350, 170));
    require_near(get_bounds(document, board.m_first), Rect(150, 150, 40, 40));
    require_near(
      get_bounds(document, board.m_second), Rect(310, 150, 40, 40));
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(document.get(board.m_second).m_header.m_constraints.m_right);
    REQUIRE(editor.undo());
    REQUIRE(!document.get(board.m_second).m_header.m_constraints.m_right);
    drag(tools, Point(250, 170), Point(350, 170), Qt::ShiftModifier);
    require_near(get_bounds(document, board.m_first), Rect(150, 150, 80, 40));
    require_near(
      get_bounds(document, board.m_second), Rect(270, 150, 80, 40));
    REQUIRE(editor.undo());
    tools.press(make_event(
      Point(250, 170), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(250, 170), Point(160, 170));
    drag_to(tools, Point(160, 170), Point(300, 170));
    tools.release(make_event(
      Point(300, 170), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    require_near(
      get_bounds(document, board.m_second), Rect(260, 150, 40, 40));
    REQUIRE(history.get_undo_count() == 1);
  }

  TEST_CASE("stack_handles") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::HORIZONTAL);
    auto row = transaction.append(
      NodeId(), make_header("Row", make_translation(100, 100)), group);
    auto last = add_rectangle(transaction, row, Rect(40, 0, 50, 60));
    auto first = add_rectangle(transaction, row, Rect(0, 0, 40, 60));
    group.m_stack = Stack(Orientation::VERTICAL);
    auto column = transaction.append(
      NodeId(), make_header("Column", make_translation(300, 100)), group);
    add_rectangle(transaction, column, Rect(0, 50, 60, 40));
    add_rectangle(transaction, column, Rect(0, 0, 60, 40));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& history = editor.get_history();
    editor.get_selection().select(row);
    auto centers = get_handle_centers(tools.draw());
    REQUIRE(centers.size() == 2);
    require_near(centers[0], Point(145, 100.5));
    require_near(centers[1], Point(145, 159.5));
    hover(tools, Point(145, 161));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::RESIZE);
    for(auto point : {Point(192, 98), Point(98, 98), Point(192, 162),
        Point(98, 162)}) {
      hover(tools, point);
      REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
    }
    for(auto point : {Point(190, 130), Point(193, 130), Point(101, 101)}) {
      hover(tools, point);
      REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    }
    drag(tools, Point(192, 98), Point(177, 177));
    REQUIRE(history.get_undo_label() == "Rotate");
    require_near(*get_local_bounds(document, row), Rect(0, 0, 90, 60));
    REQUIRE(editor.undo());
    drag(tools, Point(145, 160), Point(145, 180));
    REQUIRE(history.get_undo_label() == "Resize");
    REQUIRE(get_bounds(document, row).m_width == doctest::Approx(90));
    REQUIRE(editor.undo());
    editor.get_selection().select(column);
    centers = get_handle_centers(tools.draw());
    REQUIRE(centers.size() == 2);
    require_near(centers[0], Point(359.5, 145));
    require_near(centers[1], Point(300.5, 145));
    hover(tools, Point(362, 98));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
    editor.get_selection().select(std::vector{first, last});
    centers = get_handle_centers(tools.draw());
    REQUIRE(centers.size() == 2);
    require_near(centers[0], Point(145, 100.5));
    require_near(centers[1], Point(145, 159.5));
    for(auto point : {Point(190, 130), Point(101, 101), Point(95, 95)}) {
      hover(tools, point);
      REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    }
    drag(tools, Point(95, 95), Point(80, 80));
    REQUIRE(get_bounds(document, row) == Rect(100, 100, 90, 60));
    REQUIRE(history.get_undo_count() == 0);
  }

  TEST_CASE("text_handles") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto payload = make_text(u"Label");
    payload.m_frame = PositionedFrame();
    auto point = transaction.append(
      NodeId(), make_header("Point", make_translation(100, 100)), payload);
    payload.m_frame = AutoHeightFrame(100);
    auto automatic = transaction.append(
      NodeId(), make_header("Auto", make_translation(300, 100)), payload);
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(point);
    auto bounds = get_bounds(document, point);
    auto bottom = Point(bounds.get_center().m_x, bounds.get_bottom());
    auto centers = get_handle_centers(tools.draw());
    REQUIRE(centers.size() == 1);
    require_near(centers[0], bottom - Point(0, 0.5));
    hover(tools, bounds.get_bottom_right());
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    hover(tools, bottom + Point(0, 8));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
    hover(tools, bottom + Point(0, 10));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    hover(tools, bounds.get_top_left() - Point(5, 5));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    drag(tools, bottom, bottom + Point(0, bounds.m_height));
    auto resized = get_bounds(document, point);
    REQUIRE(resized.m_width > 1.5 * bounds.m_width);
    REQUIRE(resized.m_height > 1.5 * bounds.m_height);
    REQUIRE(document.get(point).get_text()->m_base_style.m_font.m_size >
      payload.m_base_style.m_font.m_size);
    editor.get_selection().select(automatic);
    bounds = get_bounds(document, automatic);
    centers = get_handle_centers(tools.draw());
    REQUIRE(centers.size() == 4);
    hover(tools, bounds.get_top_left() - Point(2, 2));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
    hover(tools, bounds.get_top_left() + Point(2, 2));
    REQUIRE(tools.get_cursor().m_kind != CursorKind::ROTATE);
    hover(tools, Point(bounds.get_right(), bounds.get_center().m_y));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::RESIZE);
    auto& history = editor.get_history();
    auto get_frame = [&] () -> const auto& {
      return document.get(automatic).get_text()->m_frame;
    };
    auto middle = bounds.get_center().m_x;
    drag(tools, Point(middle, bounds.get_bottom()),
      Point(middle, bounds.get_bottom() + 30));
    auto area = std::get_if<AreaFrame>(&get_frame());
    REQUIRE(area);
    REQUIRE(area->m_size.m_width == 100);
    REQUIRE(std::abs(area->m_size.m_height - bounds.m_height - 30) <= 1);
    REQUIRE(get_world_transform(document, automatic) ==
      make_translation(300, 100));
    REQUIRE(history.get_undo_label() == "Resize");
    REQUIRE(editor.undo());
    REQUIRE(std::holds_alternative<AutoHeightFrame>(get_frame()));
    auto right = Point(bounds.get_right(), bounds.get_center().m_y);
    drag(tools, right, right + Point(20, 0));
    auto width = std::get_if<AutoHeightFrame>(&get_frame());
    REQUIRE(width);
    REQUIRE(width->m_width == 120);
  }

  TEST_CASE("drag_decoration") {
    auto document = Document();
    auto board = build_board(document);
    auto area = NodeId();
    {
      auto transaction = Transaction(document);
      area = transaction.append(board.m_artboard,
        make_header("Area", make_translation(100, 300)), make_text(u"Label"));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = SnapService();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(board.m_rectangle);
    tools.press(make_event(
      Point(500, 200), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    REQUIRE(get_handle_centers(tools.draw()).size() == 11);
    drag_to(tools, Point(500, 200), Point(520, 210));
    REQUIRE(tools.draw().m_shapes.empty());
    tools.release(make_event(
      Point(520, 210), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(get_handle_centers(tools.draw()).size() == 11);
    tools.leave();
    REQUIRE(get_handle_centers(tools.draw()).size() == 12);
    tools.press(make_event(
      Point(525, 145), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(525, 145), Point(560, 230));
    REQUIRE(tools.draw().m_shapes.empty());
    tools.release(make_event(
      Point(560, 230), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(editor.get_history().get_undo_label() == "Rotate");
    editor.get_selection().select(area);
    tools.press(make_event(
      Point(250, 440), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(250, 440), Point(250, 460));
    auto overlay = tools.draw();
    REQUIRE(get_handle_centers(overlay).empty());
    REQUIRE(overlay.m_shapes.size() > 4);
    tools.release(make_event(
      Point(250, 460), Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    REQUIRE(get_bounds(document, area) == Rect(200, 400, 100, 60));
  }

  TEST_CASE("flipped_text_handles") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto payload = make_text(u"Label");
    payload.m_frame = PositionedFrame();
    payload.m_is_flipped_vertically = true;
    auto point = transaction.append(
      NodeId(), make_header("Point", make_translation(100, 100)), payload);
    payload.m_frame = AreaFrame(Size(100, 40));
    auto area = transaction.append(
      NodeId(), make_header("Area", make_translation(300, 100)), payload);
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(point);
    auto bounds = get_bounds(document, point);
    auto top = Point(bounds.get_center().m_x, bounds.get_top());
    REQUIRE(get_handle_centers(tools.draw()) ==
      std::vector{top + Point(0, 0.5)});
    hover(tools, top - Point(0, 8));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
    hover(tools, Point(top.m_x, bounds.get_bottom() + 4));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    editor.get_selection().select(area);
    auto count_lines = [&] (double y) {
      auto count = 0;
      for(auto& shape : tools.draw().m_shapes) {
        if(shape.m_radius == 0 && shape.m_size.m_height == 1 &&
            std::abs(shape.m_center.m_y - y) < 1e-9 &&
            std::abs(std::sin(shape.m_angle)) < 1e-9) {
          ++count;
        }
      }
      return count;
    };
    REQUIRE(count_lines(100) == 25);
    REQUIRE(count_lines(140) == 1);
  }

  TEST_CASE("area_text_fit") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto payload = make_text(u"Label\nLabel");
    payload.m_frame = AreaFrame(Size(100, 10));
    auto area = transaction.append(
      NodeId(), make_header("Area", make_translation(100, 100)), payload);
    auto single = make_text(u"Label");
    single.m_frame = AreaFrame(Size(100, 10));
    auto line = transaction.append(
      NodeId(), make_header("Line", make_translation(300, 100)), single);
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto red = make_color(215, 55, 63);
    auto rings = std::vector<Point>();
    auto dots = std::vector<Point>();
    auto find_overflow = [&] {
      rings.clear();
      dots.clear();
      for(auto& shape : tools.draw().m_shapes) {
        if(shape.m_stroke == red &&
            shape.m_fill == make_color(255, 255, 255)) {
          rings.push_back(shape.m_center);
        } else if(shape.m_fill == red) {
          dots.push_back(shape.m_center);
        }
      }
    };
    editor.get_selection().select(line);
    find_overflow();
    REQUIRE(rings.empty());
    REQUIRE(dots.empty());
    editor.get_selection().select(area);
    find_overflow();
    REQUIRE(rings == std::vector{Point(150, 109.5)});
    REQUIRE(dots == std::vector{Point(150, 109.5)});
    hover(tools, Point(150, 111));
    auto hovered = std::size_t(0);
    for(auto& shape : tools.draw().m_shapes) {
      if(shape.m_fill == red &&
          shape.m_radius == HandleLayout::HANDLE_OUTER_RADIUS) {
        ++hovered;
      }
    }
    REQUIRE(hovered == 1);
    tools.double_click(make_event(
      Point(150, 111), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    REQUIRE(std::get_if<AutoHeightFrame>(
      &document.get(area).get_text()->m_frame));
    REQUIRE(editor.get_history().get_undo_label() == "Resize");
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(tools.get_tool_name() == "select");
  }

  TEST_CASE("rotation_zones") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(board.m_rectangle);
    hover(tools, Point(450, 146.5));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::RESIZE);
    hover(tools, Point(450, 154.5));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::RESIZE);
    hover(tools, Point(450, 146));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    hover(tools, Point(450, 141));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    hover(tools, Point(509, 175));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    hover(tools, Point(507, 143));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
    hover(tools, Point(504, 154));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
    hover(tools, Point(496, 154));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    hover(tools, Point(497, 153));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::RESIZE);
    hover(tools, Point(508, 142));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    drag(tools, Point(507, 143), Point(482, 232));
    auto transform = get_world_transform(document, board.m_rectangle);
    REQUIRE(std::atan2(transform.m_b, transform.m_a) ==
      doctest::Approx(std::numbers::pi / 2));
    REQUIRE(editor.get_history().get_undo_label() == "Rotate");
    REQUIRE(editor.get_history().get_undo_count() == 1);
  }

  TEST_CASE("far_repeat_grid_outline") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_repeat_grid =
      RepeatGrid(Size(40, 40), 20, 20, 2, 1, Size(100, 40));
    auto grid = transaction.append(
      NodeId(), make_header("Grid", make_translation(100, 100)), group);
    auto cell = transaction.append(grid, make_header(""), Group());
    add_rectangle(transaction, cell, Rect(0, 0, 40, 40));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(make_translation(-1e7, -1e7) * make_scale(1e5, 1e5), 1,
      Size(1000, 800));
    editor.get_selection().select(grid);
    auto dashes = std::size_t(0);
    for(auto& shape : tools.draw().m_shapes) {
      if(shape.m_radius == 0 && shape.m_fill == make_color(30, 203, 64)) {
        ++dashes;
      }
    }
    REQUIRE(dashes > 0);
    REQUIRE(dashes < 1000);
  }

  TEST_CASE("repeat_grid_rotation") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_repeat_grid =
      RepeatGrid(Size(40, 40), 20, 20, 2, 1, Size(100, 40));
    auto grid = transaction.append(
      NodeId(), make_header("Grid", make_translation(100, 100)), group);
    auto cell = transaction.append(grid, make_header(""), Group());
    add_rectangle(transaction, cell, Rect(0, 0, 40, 40));
    auto second = transaction.append(
      grid, make_header("", make_translation(60, 0)), Group());
    add_rectangle(transaction, second, Rect(0, 0, 40, 40));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(grid);
    auto centers = get_handle_centers(tools.draw());
    REQUIRE(centers.size() == 2);
    require_near(centers[0], Point(199.5, 120));
    require_near(centers[1], Point(150, 139.5));
    auto dashes = std::size_t(0);
    for(auto& shape : tools.draw().m_shapes) {
      REQUIRE(!(shape.m_fill == make_color(38, 128, 235)));
      if(shape.m_radius == 0 && shape.m_fill == make_color(30, 203, 64)) {
        ++dashes;
      }
    }
    REQUIRE(dashes == 2 * 25 + 2 * 10);
    hover(tools, Point(208, 120));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
    hover(tools, Point(200, 120));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::RESIZE);
    hover(tools, Point(150, 146));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ROTATE);
    hover(tools, Point(97, 97));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    hover(tools, Point(202, 97));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    drag(tools, Point(150, 146), Point(90, 120));
    auto transform = get_world_transform(document, grid);
    REQUIRE(std::atan2(transform.m_b, transform.m_a) ==
      doctest::Approx(std::numbers::pi / 2));
    REQUIRE(editor.get_history().get_undo_label() == "Rotate Repeat Grid");
    REQUIRE(editor.get_history().get_undo_count() == 1);
  }

  TEST_CASE("edit_context_outline") {
    auto document = Document();
    auto board = build_board(document);
    auto grid = NodeId();
    auto cell = NodeId();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_repeat_grid =
        RepeatGrid(Size(40, 40), 20, 20, 1, 1, Size(40, 40));
      grid = transaction.append(board.m_artboard,
        make_header("Grid", make_translation(100, 250)), group);
      cell = transaction.append(grid, make_header(""), Group());
      add_rectangle(transaction, cell, Rect(0, 0, 40, 40));
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto get_outlines = [&] {
      auto outlines = std::vector<OverlayShape>();
      for(auto& shape : tools.draw().m_shapes) {
        if(shape.m_size.m_height == 4) {
          outlines.push_back(shape);
        }
      }
      return outlines;
    };
    REQUIRE(get_outlines().empty());
    REQUIRE(editor.get_context().enter(board.m_group));
    editor.get_selection().select(board.m_first);
    auto outlines = get_outlines();
    REQUIRE(outlines.size() == 4);
    REQUIRE(outlines[0].m_fill == make_color(38, 128, 235, 0.2));
    require_near(outlines[0].m_center, Point(200, 148));
    REQUIRE(outlines[0].m_size.m_width == 108);
    require_near(outlines[1].m_center, Point(252, 170));
    REQUIRE(outlines[1].m_size.m_width == 40);
    editor.get_context().exit();
    REQUIRE(editor.get_context().enter(grid));
    REQUIRE(editor.get_context().enter(cell));
    outlines = get_outlines();
    REQUIRE(outlines.size() == 8);
    REQUIRE(outlines[0].m_fill == make_color(38, 128, 235, 0.2));
    REQUIRE(outlines[4].m_fill == make_color(30, 203, 64, 0.2));
    type(tools, Qt::Key_Escape);
    REQUIRE(editor.get_context().get_container().is_nil());
    REQUIRE(editor.get_selection().get_nodes() == std::vector{grid});
  }

  TEST_CASE("edit_context_content") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    group.m_stack->m_padding = Margins(10, 20, 30, 40);
    group.m_stack->m_has_background = true;
    auto stack = transaction.append(
      NodeId(), make_header("Stack", make_translation(200, 200)), group);
    add_rectangle(transaction, stack, Rect(-40, -10, 160, 140));
    auto inner = transaction.append(stack, make_header("Inner"), Group());
    add_rectangle(transaction, inner, Rect(0, 0, 100, 100));
    transaction.commit();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto find_outline = [&] (Color color) {
      auto outline = std::optional<Rect>();
      for(auto& shape : tools.draw().m_shapes) {
        if(shape.m_fill == color) {
          auto dash =
            Rect(shape.m_center.m_x - 0.5, shape.m_center.m_y - 0.5, 1, 1);
          outline = outline ? unite(*outline, dash) : dash;
        }
      }
      return outline;
    };
    auto require_outline = [&] (Color color) {
      auto outline = find_outline(color);
      REQUIRE(outline);
      REQUIRE(outline->get_left() == doctest::Approx(200));
      REQUIRE(outline->get_top() == doctest::Approx(200));
      REQUIRE(outline->get_right() == doctest::Approx(300));
      REQUIRE(outline->get_bottom() == doctest::Approx(300));
    };
    auto blue = make_color(38, 128, 235, 0.5);
    auto green = make_color(30, 203, 64, 0.5);
    REQUIRE(!find_outline(blue));
    REQUIRE(editor.get_context().enter(stack));
    require_outline(blue);
    REQUIRE(editor.get_context().enter(inner));
    REQUIRE(!find_outline(blue));
    editor.get_context().exit();
    editor.get_context().exit();
    auto command =
      std::make_unique<MakeComponentCommand>(std::vector{stack});
    auto& maker = *command;
    editor.execute(std::move(command));
    REQUIRE(editor.get_context().enter(maker.get_main()));
    require_outline(green);
    REQUIRE(!find_outline(blue));
  }

  TEST_CASE("scroll_group_borders") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_scroll_group =
      ScrollGroup(ScrollDirection::VERTICAL, Size(100, 40), Point(0, 0));
    auto scroll = transaction.append(
      NodeId(), make_header("Scroll", make_translation(100, 100)), group);
    add_rectangle(transaction, scroll, Rect(0, 0, 100, 40));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(scroll);
    auto count_lines = [&] (bool is_horizontal) {
      auto count = 0;
      for(auto& shape : tools.draw().m_shapes) {
        if(shape.m_radius == 0 &&
            (std::abs(std::sin(shape.m_angle)) < 1e-9) == is_horizontal) {
          ++count;
        }
      }
      return count;
    };
    REQUIRE(count_lines(true) == 2 * 25 + 2 * 2);
    REQUIRE(count_lines(false) == 2);
  }

  TEST_CASE("scroll_group_viewport") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_scroll_group =
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 50), Point(0, 10));
    auto scroll = transaction.append(
      NodeId(), make_header("Scroll", make_translation(100, 100)), group);
    auto content = add_rectangle(transaction, scroll, Rect(0, 0, 100, 200));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& history = editor.get_history();
    auto get_scroll = [&] {
      return *document.get(scroll).get_group()->m_scroll_group;
    };
    editor.get_selection().select(scroll);
    REQUIRE(get_bounds(document, scroll) == Rect(100, 110, 100, 50));
    hover(tools, Point(150, 159.5));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::RESIZE);
    drag(tools, Point(150, 159.5), Point(150, 189.5));
    REQUIRE(get_scroll() ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 80), Point(0, 10)));
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Resize Scroll Group");
    REQUIRE(get_bounds(document, content) == Rect(100, 100, 100, 200));
    REQUIRE(editor.undo());
    drag(tools, Point(150, 110.5), Point(150, 90.5));
    REQUIRE(get_scroll() ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 70), Point(0, -10)));
    REQUIRE(get_bounds(document, content) == Rect(100, 100, 100, 200));
    REQUIRE(editor.undo());
    drag(tools, Point(150, 159.5), Point(150, 169.5), Qt::AltModifier);
    REQUIRE(get_scroll() ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 70), Point(0, 0)));
    REQUIRE(editor.undo());
    drag(tools, Point(150, 159.5), Point(150, 50), Qt::ShiftModifier);
    REQUIRE(get_scroll() ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 2), Point(0, 10)));
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(editor.undo());
    {
      auto addition = Transaction(document);
      add_rectangle(addition, scroll, Rect(0, 92, 100, 20));
      addition.commit();
    }
    auto guides = SmartGuides(tools.get_context());
    tools.get_context().set_snap_service(guides);
    drag(tools, Point(150, 159.5), Point(150, 189.5));
    REQUIRE(get_scroll() ==
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 82), Point(0, 10)));
  }

  TEST_CASE("scroll_group_context") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_scroll_group =
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 40), Point(0, 10));
    auto scroll = transaction.append(
      NodeId(), make_header("Scroll", make_translation(100, 100)), group);
    add_rectangle(transaction, scroll, Rect(0, 0, 100, 80));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    REQUIRE(editor.get_context().enter(scroll));
    auto sides = std::vector<Size>();
    auto dashes = 0;
    auto left = std::numeric_limits<double>::infinity();
    for(auto& shape : tools.draw().m_shapes) {
      if(shape.m_size.m_height == 4) {
        sides.push_back(shape.m_size);
      } else if(shape.m_size == Size(2, 1)) {
        REQUIRE(!shape.m_is_snapped);
        left = std::min(left, shape.m_center.m_x);
        ++dashes;
      }
    }
    REQUIRE(sides ==
      std::vector{Size(108, 4), Size(80, 4), Size(108, 4), Size(80, 4)});
    REQUIRE(dashes == 2 * 25);
    REQUIRE(left == 101);
  }

  TEST_CASE("scroll_group_context_viewport") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_scroll_group =
      ScrollGroup(ScrollDirection::HORIZONTAL, Size(144, 0), Point(0, 0));
    auto scroll = transaction.append(
      NodeId(), make_header("Scroll", make_translation(100, 100)), group);
    add_rectangle(transaction, scroll, Rect(0, 0, 76, 18));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    REQUIRE(editor.get_context().enter(scroll));
    auto sides = std::vector<Size>();
    for(auto& shape : tools.draw().m_shapes) {
      if(shape.m_size.m_height == 4) {
        sides.push_back(shape.m_size);
      }
    }
    REQUIRE(sides ==
      std::vector{Size(152, 4), Size(18, 4), Size(152, 4), Size(18, 4)});
  }

  TEST_CASE("line_endpoints") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto line = transaction.append(NodeId(),
      make_header("Line", make_translation(300, 300)),
      Shape(LineShape(Point(0, 0), Point(100, 50)), make_default_line_style()));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    auto snap = SnapService();
    tools.get_context().set_snap_service(snap);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& history = editor.get_history();
    auto get_points = [&] {
      auto& shape = std::get<LineShape>(
        document.get(line).get_shape()->m_geometry);
      auto transform = get_world_transform(document, line);
      return std::vector{
        transform.map(shape.m_start), transform.map(shape.m_end)};
    };
    editor.get_selection().select(line);
    auto overlay = tools.draw();
    REQUIRE(overlay.m_shapes.size() == 2);
    auto centers = get_handle_centers(overlay);
    REQUIRE(centers == std::vector{Point(300, 300), Point(400, 350)});
    hover(tools, Point(400, 300));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    drag(tools, Point(400, 350), Point(420, 330));
    REQUIRE(get_points() == std::vector{Point(300, 300), Point(420, 330)});
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Drag Handle");
    REQUIRE(editor.get_selection().get_nodes() == std::vector{line});
    REQUIRE(editor.undo());
    drag(tools, Point(400, 350), Point(450, 310), Qt::ShiftModifier);
    REQUIRE(get_points() == std::vector{Point(300, 300), Point(450, 300)});
    REQUIRE(editor.undo());
    drag(tools, Point(400, 350), Point(450, 390), Qt::ShiftModifier);
    REQUIRE(get_points() == std::vector{Point(300, 300), Point(424, 424)});
    REQUIRE(editor.undo());
    drag(tools, Point(300, 300), Point(310, 320), Qt::AltModifier);
    REQUIRE(get_points() == std::vector{Point(310, 320), Point(390, 330)});
    REQUIRE(history.get_undo_count() == 1);
    tools.press(make_event(
      Point(310, 320), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
    drag_to(tools, Point(310, 320), Point(250, 250));
    REQUIRE(get_points() == std::vector{Point(250, 250), Point(390, 330)});
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(get_points() == std::vector{Point(310, 320), Point(390, 330)});
    REQUIRE(history.get_undo_count() == 1);
  }

  TEST_CASE("scroll_group_handles") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_scroll_group =
      ScrollGroup(ScrollDirection::PANNING, Size(20, 20), Point(0, 0));
    auto scroll = transaction.append(
      NodeId(), make_header("Scroll", make_translation(100, 100)), group);
    add_rectangle(transaction, scroll, Rect(0, 0, 20, 20));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto get_pills = [&] {
      auto pills = std::vector<OverlayShape>();
      for(auto& shape : tools.draw().m_shapes) {
        if(shape.m_radius == SelectionHandles::SCROLL_HANDLE_RADIUS) {
          pills.push_back(shape);
        }
      }
      return pills;
    };
    editor.get_selection().select(scroll);
    auto pills = get_pills();
    REQUIRE(pills.size() == 2);
    require_near(pills[0].m_center, Point(119.5, 110));
    REQUIRE(pills[0].m_size == Size(10, 18));
    require_near(pills[1].m_center, Point(100.5, 110));
    REQUIRE(get_handle_centers(tools.draw()).empty());
    REQUIRE(tools.draw().m_shapes.size() == 4 * 5 + 2 + 4);
    hover(tools, Point(97, 97));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::ARROW);
    tools.set_view(make_scale(2, 2), 1, Size(1000, 800));
    REQUIRE(get_pills().size() == 4);
    hover(tools, Point(228, 200));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::RESIZE);
    click(tools, Point(220, 240));
    REQUIRE(editor.get_history().get_undo_count() == 0);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    pills = get_pills();
    REQUIRE(pills.size() == 2);
    require_near(pills[0].m_center, Point(110, 100.5));
    REQUIRE(pills[0].m_size == Size(18, 10));
    require_near(pills[1].m_center, Point(110, 119.5));
    tools.set_view(make_scale(0.25, 0.25), 1, Size(1000, 800));
    auto overlay = tools.draw();
    for(auto& shape : overlay.m_shapes) {
      if(shape.m_radius > 0) {
        REQUIRE((shape.m_size == Size(14, 8) || shape.m_size == Size(8, 14)));
      } else {
        REQUIRE(shape.m_size.m_height == 1);
      }
    }
    REQUIRE(overlay.m_shapes.size() == 8 + get_pills().size());
  }

  TEST_CASE("component_badge") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.execute(std::make_unique<MakeComponentCommand>(
      std::vector{board.m_group}));
    auto main = editor.get_selection().get_primary();
    REQUIRE(get_instance_role(document.get(main))->m_is_main);
    auto find_badge = [&] (const CanvasOverlay& overlay) {
      auto badge = std::optional<OverlayShape>();
      for(auto& shape : overlay.m_shapes) {
        if(shape.m_size == Size(SelectionHandles::BADGE_SIDE,
            SelectionHandles::BADGE_SIDE)) {
          badge = shape;
        }
      }
      return badge;
    };
    auto green = make_color(30, 203, 64);
    auto overlay = tools.draw();
    auto badge = find_badge(overlay);
    REQUIRE(badge);
    REQUIRE(badge->m_fill == green);
    REQUIRE(badge->m_angle == doctest::Approx(std::numbers::pi / 4));
    require_near(badge->m_center, Point(150.5, 150.38));
    auto handles = std::count_if(overlay.m_shapes.begin(),
      overlay.m_shapes.end(), [&] (const auto& shape) {
        return shape.m_radius == HandleLayout::HANDLE_OUTER_RADIUS &&
          shape.m_stroke == green;
      });
    REQUIRE(handles == 8);
    editor.execute(std::make_unique<DuplicateCommand>(std::vector{main}));
    auto copy = editor.get_selection().get_primary();
    REQUIRE(!get_instance_role(document.get(copy))->m_is_main);
    badge = find_badge(tools.draw());
    REQUIRE(badge);
    REQUIRE(badge->m_fill == make_color(255, 255, 255));
    REQUIRE(badge->m_stroke == green);
    tools.set_view(make_scale(0.1, 0.1), 1, Size(1000, 800));
    REQUIRE(!find_badge(tools.draw()));
  }

  TEST_CASE("hidden_selection") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    {
      auto transaction = Transaction(document);
      auto header = document.get(board.m_rectangle).m_header;
      header.m_is_visible = false;
      transaction.replace_header(header);
      transaction.commit();
    }
    editor.get_selection().select(board.m_rectangle);
    auto overlay = tools.draw();
    REQUIRE(get_handle_centers(overlay).empty());
    REQUIRE(std::any_of(overlay.m_shapes.begin(), overlay.m_shapes.end(),
      [] (const auto& shape) {
        return shape.m_fill == make_color(38, 128, 235);
      }));
    drag(tools, Point(500, 200), Point(550, 250));
    REQUIRE(get_bounds(document, board.m_rectangle) ==
      Rect(400, 150, 100, 50));
  }

  TEST_CASE("constraint_lines") {
    auto document = Document();
    auto board = build_board(document);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(board.m_group);
    auto pink = make_color(255, 74, 225, 0.5);
    auto count = [&] (const CanvasOverlay& overlay) {
      return std::count_if(overlay.m_shapes.begin(), overlay.m_shapes.end(),
        [&] (const auto& shape) {
          return shape.m_fill == pink || shape.m_stroke == pink;
        });
    };
    tools.press(make_event(Point(250, 190), Qt::LeftButton, Qt::LeftButton,
      Qt::NoModifier));
    tools.move(make_event(Point(300, 230), Qt::NoButton, Qt::LeftButton,
      Qt::NoModifier));
    REQUIRE(count(tools.draw()) >= 2);
    tools.move(make_event(Point(300, 230), Qt::NoButton, Qt::LeftButton,
      Qt::ShiftModifier));
    REQUIRE(count(tools.draw()) == 0);
    tools.release(make_event(Point(300, 230), Qt::LeftButton, Qt::NoButton,
      Qt::ShiftModifier));
    REQUIRE(count(tools.draw()) == 0);
  }

  TEST_CASE("stack_preview") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    auto stack = transaction.append(
      NodeId(), make_header("Stack", make_translation(100, 100)), group);
    auto last = add_rectangle(transaction, stack, Rect(0, 100, 100, 40));
    auto middle = add_rectangle(transaction, stack, Rect(0, 50, 100, 40));
    auto first = add_rectangle(transaction, stack, Rect(0, 0, 100, 40));
    auto payload = *document.get(stack).get_group();
    for(auto& child : document.get(stack).m_children) {
      payload.m_stack->m_spacing.emplace(child, 10);
    }
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    REQUIRE(editor.get_context().enter(stack));
    editor.get_selection().select(last);
    auto preview = [&] (const CanvasOverlay& overlay) {
      return std::count_if(overlay.m_shapes.begin(), overlay.m_shapes.end(),
        [&] (const auto& shape) {
          return shape.m_stroke == make_color(255, 0, 255, 0.6);
        });
    };
    auto lines = [&] (const CanvasOverlay& overlay) {
      return std::count_if(overlay.m_shapes.begin(), overlay.m_shapes.end(),
        [&] (const auto& shape) {
          return shape.m_fill == make_color(255, 74, 225) &&
            shape.m_size.m_height == 3;
        });
    };
    tools.press(make_event(Point(150, 220), Qt::LeftButton, Qt::LeftButton,
      Qt::NoModifier));
    tools.move(make_event(Point(160, 210), Qt::NoButton, Qt::LeftButton,
      Qt::NoModifier));
    tools.move(make_event(Point(170, 200), Qt::NoButton, Qt::LeftButton,
      Qt::NoModifier));
    auto overlay = tools.draw();
    REQUIRE(preview(overlay) == 1);
    REQUIRE(lines(overlay) == 0);
    tools.move(make_event(Point(170, 200), Qt::NoButton, Qt::LeftButton,
      Qt::AltModifier));
    overlay = tools.draw();
    REQUIRE(preview(overlay) == 0);
    REQUIRE(lines(overlay) == 1);
    auto line = std::find_if(overlay.m_shapes.begin(), overlay.m_shapes.end(),
      [&] (const auto& shape) {
        return shape.m_fill == make_color(255, 74, 225);
      });
    REQUIRE(line->m_center.m_y == doctest::Approx(195));
    REQUIRE(get_bounds(document, first).m_y == 100);
    REQUIRE(get_bounds(document, middle).m_y == 150);
    REQUIRE(get_bounds(document, last).m_y == 200);
    auto copy = editor.get_selection().get_nodes().front();
    REQUIRE(get_bounds(document, copy) == Rect(120, 180, 100, 40));
    REQUIRE(tools.get_context().get_floating() == std::vector{copy});
    tools.release(make_event(Point(170, 200), Qt::LeftButton, Qt::NoButton,
      Qt::AltModifier));
    REQUIRE(preview(tools.draw()) == 0);
    REQUIRE(document.get(stack).m_children ==
      std::vector{last, copy, middle, first});
    REQUIRE(get_bounds(document, copy).m_y == 200);
    REQUIRE(get_bounds(document, last).m_y == 250);
    REQUIRE(editor.get_history().get_undo_count() == 1);
    editor.undo();
    REQUIRE(document.get(stack).m_children.size() == 3);
    REQUIRE(get_bounds(document, last).m_y == 200);
  }

  TEST_CASE("constraint_flip") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = transaction.append(
      NodeId(), make_header("Group", make_translation(200, 200)), Group());
    add_rectangle(transaction, group, Rect(0, 0, 200, 100));
    add_rectangle(transaction, group, Rect(10, 40, 20, 20));
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(group);
    auto lengths = [&] {
      auto found = std::vector<double>();
      for(auto& shape : tools.draw().m_shapes) {
        if(shape.m_fill == make_color(255, 74, 225, 0.5)) {
          found.push_back(shape.m_size.m_width);
        }
      }
      return found;
    };
    tools.press(make_event(Point(400, 250), Qt::LeftButton, Qt::LeftButton,
      Qt::NoModifier));
    tools.move(make_event(Point(350, 250), Qt::NoButton, Qt::LeftButton,
      Qt::NoModifier));
    REQUIRE(lengths() == std::vector<double>({10}));
    tools.move(make_event(Point(0, 250), Qt::NoButton, Qt::LeftButton,
      Qt::NoModifier));
    REQUIRE(lengths() == std::vector<double>({10}));
    tools.release(make_event(Point(0, 250), Qt::LeftButton, Qt::NoButton,
      Qt::NoModifier));
  }
  TEST_CASE("first_stack_item_preview") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = Group();
    group.m_stack = Stack(Orientation::VERTICAL);
    auto stack = transaction.append(
      NodeId(), make_header("Stack", make_translation(100, 100)), group);
    add_rectangle(transaction, stack, Rect(0, 100, 100, 40));
    add_rectangle(transaction, stack, Rect(0, 50, 100, 40));
    auto first = add_rectangle(transaction, stack, Rect(0, 0, 100, 40));
    auto payload = *document.get(stack).get_group();
    for(auto& child : document.get(stack).m_children) {
      payload.m_stack->m_spacing.emplace(child, 10);
    }
    transaction.replace_payload(stack, payload);
    transaction.commit();
    document.clear_history();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    REQUIRE(editor.get_context().enter(stack));
    editor.get_selection().select(first);
    tools.press(make_event(Point(150, 120), Qt::LeftButton, Qt::LeftButton,
      Qt::NoModifier));
    tools.move(make_event(Point(150, 125), Qt::NoButton, Qt::LeftButton,
      Qt::NoModifier));
    tools.move(make_event(Point(150, 130), Qt::NoButton, Qt::LeftButton,
      Qt::NoModifier));
    auto overlay = tools.draw();
    auto slots = std::vector<Point>();
    for(auto& shape : overlay.m_shapes) {
      if(shape.m_stroke == make_color(255, 0, 255, 0.6)) {
        slots.push_back(shape.m_center);
      }
    }
    REQUIRE(slots.size() == 1);
    REQUIRE(slots.front().m_y == doctest::Approx(120));
    tools.release(make_event(Point(150, 130), Qt::LeftButton, Qt::NoButton,
      Qt::NoModifier));
  }

  TEST_CASE("selection_measured_once") {
    for(auto is_multiple : {false, true}) {
      CAPTURE(is_multiple);
      auto document = Document();
      auto board = build_board(document);
      auto text = NodeId();
      {
        auto transaction = Transaction(document);
        for(auto i = 0; i != 3; ++i) {
          auto group =
            transaction.append(board.m_group, make_header("Row"), Group());
          text = transaction.append(
            group, make_header("Label"), make_text(u"Label"));
        }
        transaction.commit();
      }
      auto count = 0;
      auto editor = Editor(document);
      auto tools = ToolManager(editor, [&] (const auto& text) {
        ++count;
        return Rect(0, 0, 200, 30);
      });
      tools.set_view(Matrix(), 1, Size(1000, 800));
      auto nodes = std::vector{board.m_group};
      if(is_multiple) {
        nodes.push_back(board.m_rectangle);
      }
      editor.get_selection().select(nodes);
      tools.draw();
      editor.execute(std::make_unique<SetOpacityCommand>(nodes, 0.75));
      tools.draw();
      count = 0;
      editor.execute(std::make_unique<SetOpacityCommand>(nodes, 0.5));
      tools.draw();
      REQUIRE(count == 0);
      editor.execute(
        std::make_unique<SetOpacityCommand>(std::vector{text}, 0.5));
      tools.draw();
      REQUIRE(count == nodes.size());
      if(!is_multiple) {
        count = 0;
        auto centers = get_handle_centers(tools.draw());
        type(tools, Qt::Key_Right);
        for(auto& center : centers) {
          center.m_x += 1;
        }
        REQUIRE(get_handle_centers(tools.draw()) == centers);
      }
      auto get_bottom = [&] {
        return std::ranges::max(
          get_handle_centers(tools.draw()), {}, &Point::m_y).m_y;
      };
      auto bottom = get_bottom();
      tools.get_context().set_text_measurer([] (const auto& text) {
        return Rect(0, 0, 200, 190);
      });
      REQUIRE(get_bottom() > bottom);
      auto header = document.get(board.m_group).m_header;
      header.m_is_locked = true;
      auto transaction = Transaction(document);
      transaction.replace_header(header);
      if(is_multiple) {
        header = document.get(board.m_rectangle).m_header;
        header.m_is_locked = true;
        transaction.replace_header(header);
      }
      transaction.commit();
      REQUIRE(get_handle_centers(tools.draw()).empty());
    }
  }

  TEST_CASE("repeat_grid_cells") {
    auto document = Document();
    auto board = build_board(document);
    auto grid = NodeId();
    auto cells = std::vector<NodeId>();
    auto layers = std::vector<NodeId>();
    {
      auto transaction = Transaction(document);
      auto group = Group();
      group.m_repeat_grid =
        RepeatGrid(Size(40, 90), 20, 20, 3, 1, Size(160, 90));
      grid = transaction.append(board.m_artboard,
        make_header("Grid", make_translation(100, 250)), group);
      for(auto i = 0; i != 3; ++i) {
        cells.push_back(transaction.append(
          grid, make_header("", make_translation(60 * i, 0)), Group()));
        layers.push_back(
          add_rectangle(transaction, cells.back(), Rect(0, 0, 40, 40)));
        layers.push_back(
          add_rectangle(transaction, cells.back(), Rect(0, 50, 40, 40)));
      }
      transaction.commit();
      document.clear_history();
    }
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& selection = editor.get_selection();
    auto& context = editor.get_context();
    auto upper = [] (int cell) {
      return Point(220 + 60 * cell, 370);
    };
    auto lower = [] (int cell) {
      return Point(220 + 60 * cell, 420);
    };
    auto enter = [&] (Point point) {
      click(tools, point);
      tools.double_click(make_event(
        point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
      tools.release(make_event(
        point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
    };
    click(tools, upper(1));
    REQUIRE(selection.get_nodes() == std::vector{grid});
    selection.clear();
    enter(upper(1));
    REQUIRE(selection.get_nodes() == std::vector{layers[2]});
    REQUIRE(context.get_container() == cells[1]);
    hover(tools, lower(2));
    REQUIRE(context.get_hover() == layers[5]);
    click(tools, lower(2));
    REQUIRE(selection.get_nodes() == std::vector{layers[5]});
    REQUIRE(context.get_container() == cells[2]);
    editor.select_all();
    REQUIRE(selection.get_nodes() == std::vector{layers[4], layers[5]});
    click(tools, upper(0), Qt::ControlModifier);
    REQUIRE(selection.get_nodes() == std::vector{layers[0]});
    REQUIRE(context.get_container() == cells[0]);
    click(tools, lower(0), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == std::vector{layers[0], layers[1]});
    click(tools, lower(1), Qt::ShiftModifier);
    REQUIRE(selection.get_nodes() == std::vector{grid});
    REQUIRE(context.get_container().is_nil());
    enter(upper(1));
    drag(tools, Point(245, 405), Point(320, 460));
    for(auto& node : selection.get_nodes()) {
      REQUIRE(!std::ranges::contains(cells, node));
    }
    enter(upper(1));
    type(tools, Qt::Key_Escape);
    REQUIRE(selection.get_nodes() == std::vector{grid});
    REQUIRE(context.get_container().is_nil());
    click(tools, Point(420, 170));
    REQUIRE(selection.get_nodes() == std::vector{board.m_rectangle});
    REQUIRE(context.get_container().is_nil());
  }
}
