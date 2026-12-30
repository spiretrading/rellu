#include <algorithm>
#include <variant>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Geometry/Contour.hpp"
#include "Rellu/Tools/PathEditTool.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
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
    tools.double_click(make_event(position, Qt::LeftButton, Qt::LeftButton));
    tools.release(make_event(position, Qt::LeftButton, Qt::NoButton));
  }

  struct Shapes {
    NodeId m_artboard;
    NodeId m_rectangle;
    NodeId m_ellipse;
  };

  Shapes build_shapes(Document& document) {
    auto shapes = Shapes();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(100, 100, 600, 400);
    artboard.m_background = SolidFill(make_color(255, 255, 255));
    shapes.m_artboard =
      transaction.append(NodeId(), make_header("Board"), artboard);
    shapes.m_rectangle = transaction.append(shapes.m_artboard,
      make_header("Rectangle", make_translation(50, 50)),
      make_rectangle_shape(100, 50));
    auto ellipse = Shape();
    ellipse.m_geometry = EllipseShape(Point(50, 50), 50, 50);
    ellipse.m_style.m_fill = SolidFill(make_color(0, 0, 255));
    shapes.m_ellipse = transaction.append(shapes.m_artboard,
      make_header("Ellipse", make_translation(300, 100)), ellipse);
    transaction.commit();
    document.clear_history();
    return shapes;
  }

  struct Setup {
    Document m_document;
    Shapes m_shapes;
    NodeId m_artboard;
    NodeId m_rectangle;
    NodeId m_ellipse;
    Editor m_editor;
    ToolManager m_tools;

    Setup()
        : m_shapes(build_shapes(m_document)),
          m_artboard(m_shapes.m_artboard),
          m_rectangle(m_shapes.m_rectangle),
          m_ellipse(m_shapes.m_ellipse),
          m_editor(m_document),
          m_tools(m_editor) {
      m_tools.set_view(Matrix(), 1, Size(1000, 800));
    }

    PathEditTool& get_tool() {
      return dynamic_cast<PathEditTool&>(m_tools.get_tool());
    }

    void edit(const NodeId& id) {
      m_editor.get_selection().select(id);
      m_tools.set_tool("path_edit");
    }

    std::vector<Contour> get_contours(const NodeId& id) const {
      return to_contours(to_path(m_document.get(id).get_shape()->m_geometry));
    }

    bool is_path(const NodeId& id) const {
      return std::holds_alternative<PathShape>(
        m_document.get(id).get_shape()->m_geometry);
    }
  };
}

TEST_SUITE("PathEditTool") {
  TEST_CASE("entering") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    double_click(tools, Point(200, 175));
    REQUIRE(tools.get_tool_name() == "path_edit");
    REQUIRE(setup.m_editor.get_selection().get_nodes() ==
      std::vector{setup.m_rectangle});
    REQUIRE(setup.get_tool().get_node(tools.get_context()) ==
      setup.m_rectangle);
    REQUIRE(!tools.draw().is_empty());
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(setup.m_editor.get_selection().get_nodes() ==
      std::vector{setup.m_rectangle});
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Return, Qt::NoModifier)));
    REQUIRE(tools.get_tool_name() == "path_edit");
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Enter, Qt::NoModifier)));
    REQUIRE(tools.get_tool_name() == "select");
    setup.m_editor.get_selection().select(setup.m_artboard);
    REQUIRE(!tools.key_press(KeyEvent(Qt::Key_Return, Qt::NoModifier)));
    REQUIRE(tools.get_tool_name() == "select");
  }

  TEST_CASE("move_point") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& history = setup.m_editor.get_history();
    setup.edit(setup.m_rectangle);
    drag(tools, Point(150, 150), Point(140, 130));
    REQUIRE(setup.is_path(setup.m_rectangle));
    REQUIRE(history.get_undo_count() == 1);
    REQUIRE(history.get_undo_label() == "Move Anchor Point");
    auto contours = setup.get_contours(setup.m_rectangle);
    REQUIRE(contours.size() == 1);
    REQUIRE(contours.front().m_is_closed);
    REQUIRE(contours.front().m_anchors.size() == 4);
    REQUIRE(contours.front().m_anchors[0] == make_anchor(Point(-10, -20)));
    REQUIRE(contours.front().m_anchors[1] == make_anchor(Point(100, 0)));
    REQUIRE(setup.get_tool().get_selection() ==
      std::vector{AnchorIndex(0, 0)});
    REQUIRE(tools.get_tool_name() == "path_edit");
    REQUIRE(setup.m_editor.undo());
    REQUIRE(setup.m_document.get(setup.m_rectangle).get_shape()->
      m_geometry == ShapeGeometry(RectangleShape(Rect(0, 0, 100, 50))));
  }

  TEST_CASE("even_odd") {
    auto setup = Setup();
    auto shape = *setup.m_document.get(setup.m_rectangle).get_shape();
    shape.m_geometry = PathShape(
      Shared(make_rectangle(Rect(0, 0, 100, 50))), FillRule::EVEN_ODD);
    auto transaction = Transaction(setup.m_document);
    transaction.replace_payload(setup.m_rectangle, shape);
    transaction.commit();
    setup.m_document.clear_history();
    setup.edit(setup.m_rectangle);
    drag(setup.m_tools, Point(150, 150), Point(140, 130));
    auto& path = std::get<PathShape>(setup.m_document.get(
      setup.m_rectangle).get_shape()->m_geometry);
    REQUIRE(path.m_fill_rule == FillRule::EVEN_ODD);
    REQUIRE(path.m_path->get_fill_rule() == FillRule::NON_ZERO);
  }

  TEST_CASE("selection") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    setup.edit(setup.m_rectangle);
    click(tools, Point(250, 150));
    REQUIRE(setup.get_tool().get_selection() ==
      std::vector{AnchorIndex(0, 1)});
    click(tools, Point(250, 200), Qt::ShiftModifier);
    REQUIRE(setup.get_tool().get_selection() ==
      std::vector{AnchorIndex(0, 1), AnchorIndex(0, 2)});
    click(tools, Point(250, 150), Qt::ShiftModifier);
    REQUIRE(setup.get_tool().get_selection() ==
      std::vector{AnchorIndex(0, 2)});
    drag(tools, Point(130, 130), Point(260, 170));
    REQUIRE(setup.get_tool().get_selection() ==
      std::vector{AnchorIndex(0, 0), AnchorIndex(0, 1)});
    REQUIRE(tools.get_tool_name() == "path_edit");
    REQUIRE(setup.m_editor.get_history().get_undo_count() == 0);
    click(tools, Point(200, 175));
    REQUIRE(setup.get_tool().get_selection().empty());
    REQUIRE(tools.get_tool_name() == "path_edit");
  }

  TEST_CASE("nudge") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    setup.edit(setup.m_rectangle);
    drag(tools, Point(130, 130), Point(260, 170));
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Right, Qt::NoModifier)));
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Right, Qt::NoModifier, true)));
    REQUIRE(tools.key_release(KeyEvent(Qt::Key_Right, Qt::NoModifier)));
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Down, Qt::ShiftModifier)));
    REQUIRE(tools.key_release(KeyEvent(Qt::Key_Down, Qt::ShiftModifier)));
    REQUIRE(setup.m_editor.get_history().get_undo_count() == 2);
    auto anchors = setup.get_contours(setup.m_rectangle).front().m_anchors;
    REQUIRE(anchors[0].m_point == Point(2, 10));
    REQUIRE(anchors[1].m_point == Point(102, 10));
    REQUIRE(anchors[2].m_point == Point(100, 50));
  }

  TEST_CASE("added_point") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    setup.edit(setup.m_rectangle);
    click(tools, Point(200, 151));
    auto anchors = setup.get_contours(setup.m_rectangle).front().m_anchors;
    REQUIRE(anchors.size() == 5);
    REQUIRE(anchors[1] == make_anchor(Point(50, 0)));
    REQUIRE(setup.get_tool().get_selection() ==
      std::vector{AnchorIndex(0, 1)});
    REQUIRE(
      setup.m_editor.get_history().get_undo_label() == "Add Anchor Point");
    drag(tools, Point(200, 150), Point(200, 140));
    anchors = setup.get_contours(setup.m_rectangle).front().m_anchors;
    REQUIRE(anchors[1] == make_anchor(Point(50, -10)));
    REQUIRE(setup.m_editor.get_history().get_undo_count() == 2);
  }

  TEST_CASE("deletion") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    setup.edit(setup.m_rectangle);
    auto& tool = setup.get_tool();
    REQUIRE(!tool.is_edit_key(tools.get_context(),
      KeyEvent(Qt::Key_Delete, Qt::NoModifier)));
    click(tools, Point(250, 200));
    REQUIRE(tool.is_edit_key(tools.get_context(),
      KeyEvent(Qt::Key_Delete, Qt::NoModifier)));
    REQUIRE(!tool.is_edit_key(tools.get_context(),
      KeyEvent(Qt::Key_A, Qt::NoModifier)));
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Delete, Qt::NoModifier)));
    auto contours = setup.get_contours(setup.m_rectangle);
    REQUIRE(contours.front().m_is_closed);
    REQUIRE(contours.front().m_anchors.size() == 3);
    REQUIRE(contours.front().m_anchors[2] == make_anchor(Point(0, 50)));
    REQUIRE(tool.get_selection().empty());
    drag(tools, Point(130, 130), Point(270, 220));
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Backspace, Qt::NoModifier)));
    REQUIRE(!setup.m_document.find(setup.m_rectangle));
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(setup.m_editor.undo());
    REQUIRE(setup.m_document.find(setup.m_rectangle));
  }

  TEST_CASE("opening") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    {
      auto transaction = Transaction(setup.m_document);
      auto shape = make_rectangle_shape(100, 50);
      shape.m_style.m_stroke = Stroke();
      shape.m_style.m_stroke->m_alignment = StrokeAlignment::INSIDE;
      transaction.replace_payload(setup.m_rectangle, shape);
      transaction.commit();
    }
    setup.edit(setup.m_rectangle);
    auto& tool = setup.get_tool();
    auto original = setup.m_document.get(setup.m_rectangle);
    auto event = KeyEvent(Qt::Key_Delete, Qt::AltModifier);
    auto& history = setup.m_editor.get_history();
    auto count = history.get_undo_count();
    REQUIRE(tool.is_edit_key(tools.get_context(), event));
    click(tools, Point(250, 200));
    REQUIRE(tools.key_press(event));
    auto contours = setup.get_contours(setup.m_rectangle);
    REQUIRE(contours.size() == 1);
    REQUIRE(!contours.front().m_is_closed);
    REQUIRE(contours.front().m_anchors == std::vector({
      make_anchor(Point(0, 0)), make_anchor(Point(100, 0)),
      make_anchor(Point(100, 50)), make_anchor(Point(0, 50))}));
    REQUIRE(setup.m_document.get(setup.m_rectangle).get_shape()->m_style.
      m_stroke->m_alignment == StrokeAlignment::CENTER);
    REQUIRE(tool.get_selection().empty());
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(history.get_undo_label() == "Delete");
    click(tools, Point(250, 200));
    REQUIRE(tools.key_press(event));
    REQUIRE(setup.get_contours(setup.m_rectangle) == contours);
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Delete, Qt::NoModifier)));
    REQUIRE(setup.get_contours(setup.m_rectangle).front().m_anchors.size() ==
      3);
    REQUIRE(setup.m_editor.undo());
    REQUIRE(setup.m_editor.undo());
    REQUIRE(setup.m_document.get(setup.m_rectangle) == original);
  }

  TEST_CASE("handles") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    setup.edit(setup.m_ellipse);
    click(tools, Point(500, 250));
    auto anchors = setup.get_contours(setup.m_ellipse).front().m_anchors;
    REQUIRE(anchors[0].m_point == Point(100, 50));
    REQUIRE(is_smooth(anchors[0]));
    auto handle = anchors[0].m_out + Point(400, 200);
    drag(tools, handle, Point(540, 250));
    anchors = setup.get_contours(setup.m_ellipse).front().m_anchors;
    REQUIRE(anchors[0].m_out == Point(140, 50));
    REQUIRE(anchors[0].m_in == Point(60, 50));
    drag(tools, Point(540, 250), Point(540, 200), Qt::AltModifier);
    anchors = setup.get_contours(setup.m_ellipse).front().m_anchors;
    REQUIRE(anchors[0].m_out == Point(140, 0));
    REQUIRE(anchors[0].m_in == Point(60, 50));
    REQUIRE(!is_smooth(anchors[0]));
    REQUIRE(setup.m_editor.get_history().get_undo_count() == 2);
    drag(tools, Point(540, 200), Point(580, 250), Qt::AltModifier);
    drag(tools, Point(580, 250), Point(580, 270));
    anchors = setup.get_contours(setup.m_ellipse).front().m_anchors;
    REQUIRE(anchors[0].m_out == Point(180, 70));
    REQUIRE(anchors[0].m_in == Point(60, 50));
  }

  TEST_CASE("decorations") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    setup.edit(setup.m_ellipse);
    auto blue = make_color(38, 128, 235);
    auto count = [&] (Size size, bool is_filled) {
      auto overlay = tools.draw();
      return std::count_if(overlay.m_shapes.begin(), overlay.m_shapes.end(),
        [&] (const auto& shape) {
          return shape.m_size == size && (!is_filled || shape.m_fill == blue);
        });
    };
    auto hover = [&] (Point position) {
      tools.move(make_event(position, Qt::NoButton, Qt::NoButton));
    };
    REQUIRE(count(Size(8, 8), false) == 4);
    REQUIRE(count(Size(6, 6), false) == 0);
    click(tools, Point(500, 250));
    REQUIRE(count(Size(8, 8), true) == 1);
    REQUIRE(count(Size(6, 6), false) == 2);
    hover(Point(401, 250));
    REQUIRE(count(Size(8, 8), true) == 2);
    click(tools, Point(401, 250), Qt::ShiftModifier);
    REQUIRE(setup.get_tool().get_selection().size() == 2);
    REQUIRE(count(Size(6, 6), false) == 0);
    hover(Point(485, 285));
    REQUIRE(count(Size(8, 8), false) == 5);
    REQUIRE(count(Size(8, 8), true) == 3);
    hover(Point(600, 400));
    REQUIRE(count(Size(8, 8), false) == 4);
  }

  TEST_CASE("handle_selection") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    setup.edit(setup.m_ellipse);
    auto offset = Point(400, 200);
    auto blue = make_color(38, 128, 235);
    auto count = [&] (Size size) {
      auto overlay = tools.draw();
      return std::count_if(overlay.m_shapes.begin(), overlay.m_shapes.end(),
        [&] (const auto& shape) {
          return shape.m_size == size && shape.m_fill == blue;
        });
    };
    click(tools, Point(500, 250));
    auto anchors = setup.get_contours(setup.m_ellipse).front().m_anchors;
    auto first = AnchorIndex(0, 0);
    click(tools, anchors[0].m_out + offset);
    REQUIRE(setup.get_tool().get_selected_handle() ==
      HandleIndex(first, HandleSide::OUT));
    REQUIRE(setup.get_tool().get_selection() == std::vector{first});
    REQUIRE(count(Size(8, 8)) == 0);
    REQUIRE(count(Size(6, 6)) == 1);
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Down, Qt::NoModifier)));
    tools.key_release(KeyEvent(Qt::Key_Down, Qt::NoModifier));
    auto moved = setup.get_contours(setup.m_ellipse).front().m_anchors;
    REQUIRE(moved[0].m_point == anchors[0].m_point);
    REQUIRE(moved[0].m_out.m_x == doctest::Approx(anchors[0].m_out.m_x));
    REQUIRE(
      moved[0].m_out.m_y == doctest::Approx(anchors[0].m_out.m_y + 1));
    REQUIRE(moved[0].m_in.m_x ==
      doctest::Approx(2 * moved[0].m_point.m_x - moved[0].m_out.m_x));
    REQUIRE(moved[0].m_in.m_y ==
      doctest::Approx(2 * moved[0].m_point.m_y - moved[0].m_out.m_y));
    auto& history = setup.m_editor.get_history();
    REQUIRE(history.get_undo_label() == "Move Control Point");
    REQUIRE(tools.key_press(KeyEvent(Qt::Key_Delete, Qt::NoModifier)));
    auto removed = setup.get_contours(setup.m_ellipse).front().m_anchors;
    REQUIRE(removed.size() == 4);
    REQUIRE(removed[0].m_out == removed[0].m_point);
    REQUIRE(removed[0].m_in == moved[0].m_in);
    REQUIRE(history.get_undo_label() == "Delete");
    REQUIRE(!setup.get_tool().get_selected_handle());
    REQUIRE(setup.get_tool().get_selection() == std::vector{first});
    click(tools, removed[0].m_in + offset);
    REQUIRE(setup.get_tool().get_selected_handle() ==
      HandleIndex(first, HandleSide::IN));
    click(tools, Point(401, 250), Qt::ShiftModifier);
    REQUIRE(!setup.get_tool().get_selected_handle());
    REQUIRE(setup.get_tool().get_selection().size() == 1);
    REQUIRE(setup.get_tool().get_selection().front() != first);
  }

  TEST_CASE("toggle") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    setup.edit(setup.m_rectangle);
    double_click(tools, Point(250, 150));
    auto anchors = setup.get_contours(setup.m_rectangle).front().m_anchors;
    REQUIRE(is_smooth(anchors[1]));
    REQUIRE(setup.m_editor.get_history().get_undo_count() == 1);
    double_click(tools, Point(250, 150));
    anchors = setup.get_contours(setup.m_rectangle).front().m_anchors;
    REQUIRE(anchors[1] == make_anchor(Point(100, 0)));
    REQUIRE(setup.m_editor.get_history().get_undo_count() == 2);
  }

  TEST_CASE("click_away") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    setup.edit(setup.m_rectangle);
    click(tools, Point(450, 250));
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(setup.m_editor.get_selection().get_nodes() ==
      std::vector{setup.m_ellipse});
    setup.edit(setup.m_rectangle);
    click(tools, Point(900, 700));
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(setup.m_editor.get_selection().is_empty());
    setup.edit(setup.m_rectangle);
    setup.m_editor.get_selection().select(
      std::vector{setup.m_rectangle, setup.m_ellipse});
    click(tools, Point(150, 150));
    REQUIRE(tools.get_tool_name() == "select");
  }

  TEST_CASE("snapping") {
    auto setup = Setup();
    setup.edit(setup.m_rectangle);
    drag(setup.m_tools, Point(150, 150), Point(198, 247));
    auto contours = setup.get_contours(setup.m_rectangle);
    auto transform = get_world_transform(setup.m_document, setup.m_rectangle);
    REQUIRE(transform.map(contours.front().m_anchors[0].m_point) ==
      Point(198, 250));
  }
}
