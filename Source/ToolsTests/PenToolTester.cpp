#include <algorithm>
#include <cmath>
#include <numbers>
#include <variant>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Geometry/Contour.hpp"
#include "Rellu/Tools/PathEditTool.hpp"
#include "Rellu/Tools/PenTool.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  NodeId build_artboard(Document& document) {
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(100, 100, 600, 400);
    artboard.m_background = SolidFill(make_color(255, 255, 255));
    auto id = transaction.append(NodeId(), make_header("Board"), artboard);
    transaction.commit();
    document.clear_history();
    return id;
  }

  PointerEvent make_event(Point position, Qt::MouseButton button,
      Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = {}) {
    return PointerEvent(position, button, buttons, modifiers);
  }

  void click(ToolManager& tools, Point position,
      Qt::KeyboardModifiers modifiers = {}) {
    tools.press(
      make_event(position, Qt::LeftButton, Qt::LeftButton, modifiers));
    tools.release(
      make_event(position, Qt::LeftButton, Qt::NoButton, modifiers));
  }

  void drag(ToolManager& tools, Point from, Point to,
      Qt::KeyboardModifiers modifiers = {}) {
    tools.press(make_event(from, Qt::LeftButton, Qt::LeftButton, modifiers));
    for(auto i = 1; i <= 4; ++i) {
      tools.move(make_event(interpolate(from, to, i / 4.0), Qt::NoButton,
        Qt::LeftButton, modifiers));
    }
    tools.release(make_event(to, Qt::LeftButton, Qt::NoButton, modifiers));
  }

  void double_click(ToolManager& tools, Point position) {
    click(tools, position);
    tools.double_click(
      make_event(position, Qt::LeftButton, Qt::LeftButton));
    tools.release(make_event(position, Qt::LeftButton, Qt::NoButton));
  }

  struct Setup {
    Document m_document;
    NodeId m_artboard;
    Editor m_editor;
    ToolManager m_tools;

    Setup()
        : m_artboard(build_artboard(m_document)),
          m_editor(m_document),
          m_tools(m_editor) {
      m_tools.set_view(Matrix(), 1, Size(1000, 800));
      m_tools.set_tool("pen");
    }

    PenTool& get_pen() {
      return dynamic_cast<PenTool&>(m_tools.get_tool());
    }

    NodeId get_drawn() const {
      auto& nodes = m_editor.get_selection().get_nodes();
      REQUIRE(nodes.size() == 1);
      return nodes.front();
    }

    std::vector<Contour> get_contours(const NodeId& id) const {
      auto& geometry = m_document.get(id).get_shape()->m_geometry;
      return to_contours(*std::get<PathShape>(geometry).m_path);
    }
  };
}

TEST_SUITE("PenTool") {
  TEST_CASE("corner_points") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& history = setup.m_editor.get_history();
    REQUIRE(tools.get_cursor().m_kind == CursorKind::PEN);
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    auto& node = setup.m_document.get(id);
    REQUIRE(node.m_parent == setup.m_artboard);
    REQUIRE(node.m_header.m_name == "Path 1");
    REQUIRE(node.m_header.m_transform == Matrix());
    REQUIRE(node.get_shape()->m_style == make_default_path_style());
    REQUIRE(setup.get_contours(id) ==
      std::vector{Contour(std::vector{make_anchor(Point(50, 50))}, false)});
    REQUIRE(setup.get_pen().get_path(tools.get_context()) == id);
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Draw Path");
    click(tools, Point(250, 150));
    click(tools, Point(250, 250));
    REQUIRE(history.get_undo_count() == 3);
    REQUIRE(history.get_undo_label() == "Add Anchor Point");
    auto path = Path();
    path.move_to(Point(50, 50));
    path.line_to(Point(150, 50));
    path.line_to(Point(150, 150));
    REQUIRE(*std::get<PathShape>(setup.m_document.get(id).get_shape()->
      m_geometry).m_path == path);
    tools.move(make_event(Point(300, 300), Qt::NoButton, Qt::NoButton));
    REQUIRE(!tools.draw().is_empty());
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Return, Qt::NoModifier)));
    REQUIRE(setup.get_pen().get_path(tools.get_context()) == id);
    REQUIRE(!tools.draw().is_empty());
    tools.cancel();
    REQUIRE(setup.get_pen().get_path(tools.get_context()).is_nil());
    REQUIRE(tools.get_tool_name() == "pen");
    click(tools, Point(600, 400));
    auto second = setup.get_drawn();
    REQUIRE(second != id);
    REQUIRE(setup.m_document.get(second).m_header.m_name == "Path 2");
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(setup.get_pen().get_path(tools.get_context()).is_nil());
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(tools.get_tool_name() == "select");
  }

  TEST_CASE("entered_boolean_group") {
    auto setup = Setup();
    auto& document = setup.m_document;
    auto shape = Shape();
    shape.m_geometry = CompoundShape(
      CompoundOperation::UNION, Shared(make_rectangle(Rect(0, 0, 40, 40))));
    shape.m_style.m_fill = SolidFill(make_color(1, 2, 3));
    shape.m_style.m_stroke = Stroke(make_color(4, 5, 6), 3);
    auto header = make_header("Union", make_translation(50, 50));
    header.m_opacity = 0.5;
    header.m_blend_mode = BlendMode::MULTIPLY;
    auto transaction = Transaction(document);
    auto compound = transaction.append(setup.m_artboard, header, shape);
    transaction.append(
      compound, make_header("Rectangle"), make_rectangle_shape(40, 40));
    transaction.commit();
    REQUIRE(setup.m_editor.get_context().enter(compound));
    auto& tools = setup.m_tools;
    click(tools, Point(300, 300));
    click(tools, Point(340, 300));
    click(tools, Point(340, 340));
    auto& node = document.get(setup.get_drawn());
    REQUIRE(node.m_parent == compound);
    REQUIRE(node.m_header.m_opacity == 0.5);
    REQUIRE(node.m_header.m_blend_mode == BlendMode::MULTIPLY);
    REQUIRE(node.get_shape()->m_style == shape.m_style);
    REQUIRE(setup.get_contours(node.get_id()).front().m_anchors.size() == 3);
  }

  TEST_CASE("escape") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& editor = setup.m_editor;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 150));
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(tools.get_tool_name() == "path_edit");
    REQUIRE(editor.get_selection().get_nodes() == std::vector{id});
    tools.set_tool("pen");
    click(tools, Point(400, 400));
    auto single = setup.get_drawn();
    REQUIRE(single != id);
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(!setup.m_document.find(single));
    REQUIRE(editor.get_history().get_undo_label() == "Cancel Path Drawing");
    REQUIRE(tools.get_tool_name() == "pen");
    editor.get_selection().select(id);
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(editor.get_selection().is_empty());
    REQUIRE(tools.get_tool_name() == "pen");
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(tools.get_tool_name() == "select");
  }

  TEST_CASE("smooth_points") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    drag(tools, Point(150, 150), Point(150, 100));
    auto id = setup.get_drawn();
    drag(tools, Point(250, 150), Point(300, 150));
    drag(tools, Point(350, 250), Point(350, 300));
    REQUIRE(setup.m_editor.get_history().get_undo_count() == 3);
    auto contours = setup.get_contours(id);
    REQUIRE(contours.size() == 1);
    auto& anchors = contours.front().m_anchors;
    REQUIRE(anchors.size() == 3);
    REQUIRE(anchors[0].m_out == Point(50, 0));
    REQUIRE(anchors[1] == Anchor(Point(150, 50), Point(100, 50),
      Point(200, 50)));
    REQUIRE(is_smooth(anchors[1]));
    REQUIRE(anchors[2].m_in == Point(250, 100));
  }

  TEST_CASE("broken_handles") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    tools.press(make_event(Point(250, 150), Qt::LeftButton, Qt::LeftButton));
    tools.move(make_event(Point(300, 150), Qt::NoButton, Qt::LeftButton));
    tools.move(make_event(
      Point(300, 200), Qt::NoButton, Qt::LeftButton, Qt::AltModifier));
    tools.release(make_event(
      Point(300, 200), Qt::LeftButton, Qt::NoButton, Qt::AltModifier));
    click(tools, Point(350, 300));
    auto anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 3);
    REQUIRE(anchors[1] == Anchor(Point(150, 50), Point(100, 50),
      Point(200, 100)));
    REQUIRE(!is_smooth(anchors[1]));
  }

  TEST_CASE("control_points_while_drawing") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& history = setup.m_editor.get_history();
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    drag(tools, Point(250, 150), Point(300, 150));
    tools.move(make_event(Point(300, 151), Qt::NoButton, Qt::NoButton));
    REQUIRE(tools.get_cursor() == ToolCursor());
    drag(tools, Point(300, 150), Point(300, 200));
    REQUIRE(history.get_undo_label() == "Move Control Point");
    auto anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 2);
    REQUIRE(anchors[1].m_point == Point(150, 50));
    REQUIRE(anchors[1].m_in == Point(100, 0));
    drag(tools, Point(200, 100), Point(200, 200), Qt::AltModifier);
    anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors[1].m_in == Point(100, 100));
    REQUIRE(setup.get_pen().get_path(tools.get_context()) == id);
    click(tools, Point(450, 150));
    anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 3);
    REQUIRE(anchors[1] == Anchor(Point(150, 50), Point(100, 100),
      Point(200, 100)));
  }

  TEST_CASE("anchor_moved_while_drawing") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& history = setup.m_editor.get_history();
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 150));
    click(tools, Point(350, 250));
    auto count = history.get_undo_count();
    click(tools, Point(251, 150), Qt::AltModifier);
    REQUIRE(history.get_undo_count() == count);
    REQUIRE(setup.get_contours(id).front().m_anchors.size() == 3);
    drag(tools, Point(251, 150), Point(251, 120), Qt::AltModifier);
    REQUIRE(history.get_undo_label() == "Move Anchor Point");
    auto anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 3);
    REQUIRE(anchors[1] == make_anchor(Point(150, 20)));
    drag(tools, Point(350, 250), Point(350, 230));
    anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 3);
    REQUIRE(anchors[2] == make_anchor(Point(250, 130)));
    REQUIRE(setup.get_pen().get_path(tools.get_context()) == id);
    click(tools, Point(450, 250));
    anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 4);
    REQUIRE(anchors[3].m_point == Point(350, 150));
  }

  TEST_CASE("constraint") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 160), Qt::ShiftModifier);
    click(tools, Point(345, 250), Qt::ShiftModifier);
    drag(tools, Point(345, 350), Point(395, 360), Qt::ShiftModifier);
    auto anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 4);
    REQUIRE(anchors[1].m_point == Point(150, 50));
    auto side = std::sqrt((95.0 * 95.0 + 100.0 * 100.0) / 2);
    REQUIRE(anchors[2].m_point.m_x == doctest::Approx(150 + side));
    REQUIRE(anchors[2].m_point.m_y == doctest::Approx(50 + side));
    auto handle = anchors[3].m_point - anchors[3].m_in;
    REQUIRE(std::atan2(handle.m_y, handle.m_x) ==
      doctest::Approx(std::numbers::pi / 12));
    REQUIRE(length(handle) == doctest::Approx(
      length(Point(295, 260) - anchors[3].m_point)));
  }

  TEST_CASE("close") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 150));
    click(tools, Point(250, 250));
    tools.move(make_event(Point(152, 149), Qt::NoButton, Qt::NoButton));
    REQUIRE(tools.get_cursor() == ToolCursor());
    tools.move(make_event(Point(400, 400), Qt::NoButton, Qt::NoButton));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::PEN);
    click(tools, Point(153, 148));
    REQUIRE(setup.m_editor.get_history().get_undo_count() == 4);
    REQUIRE(setup.m_editor.get_history().get_undo_label() == "Close Path");
    auto contours = setup.get_contours(id);
    REQUIRE(contours.size() == 1);
    REQUIRE(contours.front().m_is_closed);
    REQUIRE(contours.front().m_anchors.size() == 3);
    REQUIRE(tools.get_tool_name() == "path_edit");
    REQUIRE(setup.m_editor.get_selection().get_nodes() == std::vector{id});
    tools.move(make_event(Point(400, 400), Qt::NoButton, Qt::NoButton));
    REQUIRE(dynamic_cast<PathEditTool&>(tools.get_tool()).get_selection() ==
      std::vector{AnchorIndex(0, 0)});
  }

  TEST_CASE("close_with_drag") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 150));
    click(tools, Point(250, 250));
    drag(tools, Point(150, 150), Point(150, 200));
    auto contour = setup.get_contours(id).front();
    REQUIRE(contour.m_is_closed);
    REQUIRE(contour.m_anchors[0] == Anchor(Point(50, 50), Point(50, 0),
      Point(50, 100)));
    REQUIRE(setup.m_editor.get_history().get_undo_count() == 4);
  }

  TEST_CASE("toggle") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 250));
    click(tools, Point(350, 150));
    tools.cancel();
    tools.double_click(make_event(Point(250, 250), Qt::LeftButton,
      Qt::LeftButton));
    tools.release(make_event(Point(250, 250), Qt::LeftButton, Qt::NoButton));
    auto anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 3);
    REQUIRE(is_smooth(anchors[1]));
    REQUIRE(anchors[1].m_in.m_y == doctest::Approx(150));
    REQUIRE(
      setup.m_editor.get_history().get_undo_label() == "Convert Point Type");
    tools.double_click(make_event(Point(250, 250), Qt::LeftButton,
      Qt::LeftButton));
    tools.release(make_event(Point(250, 250), Qt::LeftButton, Qt::NoButton));
    anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors[1] == make_anchor(Point(150, 150)));
  }

  TEST_CASE("double_click") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 250));
    double_click(tools, Point(350, 150));
    auto anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 3);
    REQUIRE(anchors[2].m_in.m_x == doctest::Approx(250 - 100.0 / 3));
    REQUIRE(anchors[2].m_in.m_y == doctest::Approx(50 + 100.0 / 3));
  }

  TEST_CASE("undo") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& editor = setup.m_editor;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 150));
    click(tools, Point(250, 250));
    REQUIRE(editor.undo());
    REQUIRE(setup.get_contours(id).front().m_anchors.size() == 2);
    REQUIRE(setup.get_pen().get_path(tools.get_context()) == id);
    click(tools, Point(150, 250));
    auto anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 3);
    REQUIRE(anchors[2].m_point == Point(50, 150));
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    REQUIRE(editor.undo());
    REQUIRE(!setup.m_document.find(id));
    REQUIRE(setup.get_pen().get_path(tools.get_context()).is_nil());
    click(tools, Point(400, 400));
    REQUIRE(setup.get_drawn() != id);
    REQUIRE(setup.get_contours(setup.get_drawn()).front().m_anchors.size() ==
      1);
  }

  TEST_CASE("continuation") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 150));
    tools.cancel();
    auto& history = setup.m_editor.get_history();
    auto count = history.get_undo_count();
    click(tools, Point(250, 150));
    REQUIRE(setup.get_pen().get_path(tools.get_context()) == id);
    REQUIRE(history.get_undo_label() == "Extend Path");
    REQUIRE(history.get_undo_count() == count + 1);
    click(tools, Point(250, 250));
    REQUIRE(history.get_undo_label() == "Add Anchor Point");
    tools.cancel();
    click(tools, Point(150, 150));
    REQUIRE(history.get_undo_label() == "Extend Path");
    click(tools, Point(150, 250));
    tools.cancel();
    auto contours = setup.get_contours(id);
    REQUIRE(contours.size() == 1);
    auto& anchors = contours.front().m_anchors;
    REQUIRE(anchors.size() == 4);
    REQUIRE(anchors[0].m_point == Point(150, 150));
    REQUIRE(anchors[1].m_point == Point(150, 50));
    REQUIRE(anchors[2].m_point == Point(50, 50));
    REQUIRE(anchors[3].m_point == Point(50, 150));
    REQUIRE(setup.m_document.get_children(setup.m_artboard).size() == 1);
  }

  TEST_CASE("curved_continuation") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto id = NodeId();
    {
      auto transaction = Transaction(setup.m_document);
      auto outline = Path();
      outline.move_to(Point(50, 50));
      outline.cubic_to(Point(50, 20), Point(130, 40), Point(150, 50));
      auto shape = Shape(PathShape(
        Shared(std::move(outline)), FillRule::NON_ZERO),
        make_default_path_style());
      id = transaction.append(
        setup.m_artboard, make_header("Arc"), std::move(shape));
      transaction.commit();
    }
    auto make_line = [&] (Point end, Point target) {
      click(tools, end);
      click(tools, target);
      tools.cancel();
      return setup.get_contours(id).front().m_anchors;
    };
    auto anchors = make_line(Point(250, 150), Point(350, 250));
    REQUIRE(anchors.size() == 3);
    REQUIRE(anchors[1].m_in == Point(130, 40));
    REQUIRE(anchors[1].m_out == Point(170, 60));
    REQUIRE(anchors[2] == make_anchor(Point(250, 150)));
    anchors = make_line(Point(150, 150), Point(150, 350));
    REQUIRE(anchors.size() == 4);
    REQUIRE(anchors[2].m_in == Point(50, 20));
    REQUIRE(anchors[2].m_out == Point(50, 80));
    REQUIRE(anchors[3] == make_anchor(Point(50, 250)));
  }

  TEST_CASE("unselected_continuation") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 150));
    tools.cancel();
    setup.m_editor.get_selection().clear();
    tools.move(make_event(Point(250, 152), Qt::NoButton, Qt::NoButton));
    auto get_ends = [&] {
      auto ends = std::vector<std::pair<Point, Color>>();
      for(auto& shape : tools.draw().m_shapes) {
        if(shape.m_size == Size(8, 8)) {
          ends.emplace_back(shape.m_center, shape.m_fill);
        }
      }
      return ends;
    };
    REQUIRE(get_ends() == std::vector({
      std::pair(Point(150, 150), make_color(255, 255, 255)),
      std::pair(Point(250, 150), make_color(38, 128, 235))}));
    click(tools, Point(250, 152));
    REQUIRE(setup.get_pen().get_path(tools.get_context()) == id);
    REQUIRE(setup.get_drawn() == id);
    auto& history = setup.m_editor.get_history();
    REQUIRE(history.get_undo_label() == "Extend Path");
    click(tools, Point(250, 250));
    REQUIRE(history.get_undo_label() == "Add Anchor Point");
    tools.cancel();
    REQUIRE(setup.get_contours(id).front().m_anchors.size() == 3);
    REQUIRE(setup.m_document.get_children(setup.m_artboard).size() == 1);
  }

  TEST_CASE("continuation_in_copy") {
    auto setup = Setup();
    auto& document = setup.m_document;
    auto& editor = setup.m_editor;
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto source = setup.get_drawn();
    click(tools, Point(250, 150));
    tools.cancel();
    auto component = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(
        std::vector{source}))).get_component();
    auto insert = [&] (Point position) {
      auto instance =
        static_cast<const InsertInstanceCommand&>(*editor.execute(
          std::make_unique<InsertInstanceCommand>(component, setup.m_artboard,
            make_translation(position.m_x, position.m_y)))).get_instance();
      return document.get_children(instance).front();
    };
    auto copy = insert(Point(200, 200));
    auto other = insert(Point(200, 300));
    REQUIRE(document.get(copy).get_reference());
    auto count = document.get_children(setup.m_artboard).size();
    auto get_points = [&] (const NodeId& id) {
      auto path = load_path(document, id);
      REQUIRE(path);
      auto points = std::vector<Point>();
      for(auto& anchor : path->m_contours.front().m_anchors) {
        points.push_back(path->m_transform.map(anchor.m_point));
      }
      return points;
    };
    auto points = get_points(copy);
    REQUIRE(points.size() == 2);
    auto source_points = get_points(source);
    auto other_points = get_points(other);
    editor.get_context().enclose(std::vector{copy});
    editor.get_selection().select(copy);
    tools.set_tool("pen");
    click(tools, points.back());
    REQUIRE(setup.get_pen().get_path(tools.get_context()) == copy);
    auto end = points.back() + Point(0, 60);
    click(tools, end);
    tools.cancel();
    points.push_back(end);
    REQUIRE(get_points(copy) == points);
    REQUIRE(get_points(source) == source_points);
    REQUIRE(get_points(other) == other_points);
    REQUIRE(document.get_children(setup.m_artboard).size() == count);
    REQUIRE(editor.get_history().undo());
    points.pop_back();
    REQUIRE(get_points(copy) == points);
  }

  TEST_CASE("closed_continuation") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& document = setup.m_document;
    auto& history = setup.m_editor.get_history();
    auto id = NodeId();
    {
      auto transaction = Transaction(document);
      auto outline = Path();
      outline.move_to(Point(50, 50));
      outline.line_to(Point(150, 50));
      outline.cubic_to(Point(150, 80), Point(180, 150), Point(150, 150));
      outline.line_to(Point(50, 50));
      outline.close();
      auto shape = Shape(PathShape(
        Shared(std::move(outline)), FillRule::NON_ZERO),
        make_default_path_style());
      shape.m_style.m_stroke->m_alignment = StrokeAlignment::INSIDE;
      id = transaction.append(
        setup.m_artboard, make_header("Outline"), std::move(shape));
      transaction.commit();
    }
    auto closed = *document.get(id).get_shape();
    auto count = history.get_undo_count();
    tools.move(make_event(Point(250, 150), Qt::NoButton, Qt::NoButton));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::PEN);
    tools.move(make_event(Point(150, 150), Qt::NoButton, Qt::NoButton));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::PEN_EXTEND);
    click(tools, Point(150, 150));
    REQUIRE(setup.get_drawn() == id);
    REQUIRE(setup.get_pen().get_path(tools.get_context()) == id);
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(history.get_undo_label() == "Extend Path");
    auto contours = setup.get_contours(id);
    REQUIRE(contours.size() == 1);
    REQUIRE(!contours.front().m_is_closed);
    REQUIRE(contours.front().m_anchors.size() == 3);
    REQUIRE(contours.front().m_anchors[0] == make_anchor(Point(50, 50)));
    REQUIRE(contours.front().m_anchors[2].m_point == Point(150, 150));
    REQUIRE(document.get(id).get_shape()->m_style.m_stroke->m_alignment ==
      StrokeAlignment::CENTER);
    click(tools, Point(150, 250));
    auto anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 4);
    REQUIRE(anchors[2].m_out == Point(120, 150));
    REQUIRE(anchors[3].m_point == Point(50, 150));
    click(tools, Point(150, 150));
    REQUIRE(setup.get_contours(id).front().m_is_closed);
    REQUIRE(setup.m_editor.undo());
    REQUIRE(setup.m_editor.undo());
    REQUIRE(setup.m_editor.undo());
    REQUIRE(*document.get(id).get_shape() == closed);
    REQUIRE(document.get_children(setup.m_artboard).size() == 1);
    tools.set_tool("select");
    tools.set_tool("pen");
    setup.m_editor.get_selection().select(id);
    click(tools, Point(150, 150));
    REQUIRE(!setup.get_contours(id).front().m_is_closed);
  }

  TEST_CASE("continuation_with_several_contours") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto id = NodeId();
    {
      auto transaction = Transaction(setup.m_document);
      auto outline = Path();
      outline.move_to(Point(20, 20));
      outline.line_to(Point(80, 20));
      outline.move_to(Point(20, 100));
      outline.line_to(Point(80, 100));
      auto shape = Shape(PathShape(
        Shared(std::move(outline)), FillRule::NON_ZERO),
        make_default_path_style());
      id = transaction.append(
        setup.m_artboard, make_header("Lines"), std::move(shape));
      transaction.commit();
    }
    auto& pen = setup.get_pen();
    auto original = setup.get_contours(id);
    setup.m_editor.get_selection().select(id);
    for(auto& point : {Point(120, 120), Point(180, 120), Point(120, 200)}) {
      click(tools, point);
      REQUIRE(pen.get_path(tools.get_context()).is_nil());
      REQUIRE(setup.get_contours(id) == original);
    }
    click(tools, Point(180, 200));
    REQUIRE(pen.get_path(tools.get_context()) == id);
    click(tools, Point(180, 300));
    auto contours = setup.get_contours(id);
    REQUIRE(contours.size() == 2);
    REQUIRE(contours[0] == original[0]);
    REQUIRE(contours[1].m_anchors.size() == 3);
    REQUIRE(contours[1].m_anchors[2] == make_anchor(Point(80, 200)));
  }

  TEST_CASE("added_point") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(350, 150));
    tools.cancel();
    click(tools, Point(250, 151));
    auto anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 3);
    REQUIRE(anchors[1].m_point == Point(150, 50));
    REQUIRE(
      setup.m_editor.get_history().get_undo_label() == "Add Anchor Point");
    REQUIRE(setup.get_pen().get_path(tools.get_context()).is_nil());
  }

  TEST_CASE("point_added_while_drawing") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(350, 150));
    click(tools, Point(350, 300));
    auto has_new_anchor = [&] {
      auto overlay = tools.draw();
      return std::any_of(overlay.m_shapes.begin(), overlay.m_shapes.end(),
        [] (const auto& shape) {
          return shape.m_size == Size(8, 8) &&
            shape.m_fill == make_color(38, 128, 235) &&
            distance(shape.m_center, Point(250, 150)) < 1e-6;
        });
    };
    tools.move(make_event(Point(250, 151), Qt::NoButton, Qt::NoButton));
    REQUIRE(has_new_anchor());
    tools.move(make_event(Point(250, 250), Qt::NoButton, Qt::NoButton));
    REQUIRE(!has_new_anchor());
    click(tools, Point(250, 151));
    REQUIRE(
      setup.m_editor.get_history().get_undo_label() == "Add Anchor Point");
    REQUIRE(setup.get_pen().get_path(tools.get_context()) == id);
    auto anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 4);
    REQUIRE(anchors[1].m_point == Point(150, 50));
    click(tools, Point(450, 300));
    anchors = setup.get_contours(id).front().m_anchors;
    REQUIRE(anchors.size() == 5);
    REQUIRE(anchors.back().m_point == Point(350, 200));
  }

  TEST_CASE("tool_change") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    click(tools, Point(150, 150));
    auto id = setup.get_drawn();
    click(tools, Point(250, 150));
    tools.set_tool("select");
    tools.set_tool("pen");
    REQUIRE(setup.get_pen().get_path(tools.get_context()).is_nil());
    REQUIRE(setup.get_contours(id).front().m_anchors.size() == 2);
    click(tools, Point(400, 400));
    auto single = setup.get_drawn();
    REQUIRE(single != id);
    tools.set_tool("select");
    REQUIRE(!setup.m_document.find(single));
  }

  TEST_CASE("snapping") {
    auto setup = Setup();
    click(setup.m_tools, Point(203, 302));
    click(setup.m_tools, Point(402, 397));
    auto id = setup.get_drawn();
    auto contours = setup.get_contours(id);
    auto transform = get_world_transform(setup.m_document, id);
    REQUIRE(transform.map(contours.front().m_anchors[0].m_point) ==
      Point(203, 300));
    REQUIRE(transform.map(contours.front().m_anchors[1].m_point) ==
      Point(400, 397));
    click(setup.m_tools, Point(599, 497), Qt::ControlModifier);
    contours = setup.get_contours(id);
    REQUIRE(transform.map(contours.front().m_anchors[2].m_point) ==
      Point(599, 497));
  }
}
