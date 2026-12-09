#include <algorithm>
#include <numbers>
#include <doctest/doctest.h>
#include "Rellu/Tools/ArtboardViewport.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  PointerEvent make_event(
      Point position, Qt::MouseButton button, Qt::MouseButtons buttons) {
    return PointerEvent(position, button, buttons, Qt::KeyboardModifiers());
  }

  void drag(ToolManager& tools, Point from, Point to) {
    tools.press(make_event(from, Qt::LeftButton, Qt::LeftButton));
    for(auto i = 1; i <= 4; ++i) {
      tools.move(make_event(
        interpolate(from, to, i / 4.0), Qt::NoButton, Qt::LeftButton));
    }
    tools.release(make_event(to, Qt::LeftButton, Qt::NoButton));
  }

  NodeId add_artboard(Document& document, Rect frame,
      std::optional<double> viewport) {
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = frame;
    artboard.m_viewport_height = viewport;
    auto id = transaction.append(NodeId(), make_header("Board"), artboard);
    transaction.append(id, make_header("Rectangle", make_translation(50, 60)),
      make_rectangle_shape(40, 40));
    transaction.commit();
    document.clear_history();
    return id;
  }

  std::optional<double> get_viewport(
      const Document& document, const NodeId& id) {
    return document.get(id).get_artboard()->m_viewport_height;
  }
}

TEST_SUITE("ArtboardViewport") {
  TEST_CASE("handle") {
    auto document = Document();
    auto board = add_artboard(document, Rect(100, 100, 400, 600), 200);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& context = tools.get_context();
    auto viewport = ArtboardViewport();
    REQUIRE(!viewport.get_handle(context));
    editor.get_selection().select(board);
    REQUIRE(viewport.get_artboard(context) == board);
    REQUIRE(viewport.get_handle(context) == Rect(80, 292.5, 20, 14));
    auto cursor = viewport.hover(context, Point(90, 299));
    REQUIRE(cursor);
    REQUIRE(cursor->m_kind == CursorKind::RESIZE);
    REQUIRE(cursor->m_angle == doctest::Approx(std::numbers::pi / 2));
    REQUIRE(!viewport.hover(context, Point(105, 399)));
    auto overlay = CanvasOverlay();
    viewport.draw(context, overlay);
    auto dashes = 0;
    auto grips = 0;
    auto tabs = 0;
    for(auto& shape : overlay.m_shapes) {
      if(shape.m_fill == make_color(38, 128, 235)) {
        if(shape.m_size.m_height == 1) {
          REQUIRE(shape.m_center.m_y == 299.5);
          ++dashes;
        } else {
          ++tabs;
        }
      } else if(shape.m_fill == make_color(255, 255, 255)) {
        ++grips;
      }
    }
    REQUIRE(dashes == 58);
    REQUIRE(tabs == 2);
    REQUIRE(grips == 2);
    tools.set_view(make_scale(0.3, 0.3), 1, Size(1000, 800));
    REQUIRE(viewport.get_handle(context) == Rect(16, 85.5, 14, 8));
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto rectangle = document.get(board).m_children.front();
    editor.get_selection().select(rectangle);
    REQUIRE(viewport.get_artboard(context) == board);
    auto other = add_artboard(document, Rect(600, 100, 200, 200), 100);
    editor.get_selection().select(std::vector{board, other});
    REQUIRE(viewport.get_artboard(context).is_nil());
    overlay = CanvasOverlay();
    viewport.draw(context, overlay);
    REQUIRE(!overlay.m_shapes.empty());
    auto full = add_artboard(document, Rect(100, 800, 200, 200), 200);
    editor.get_selection().select(full);
    REQUIRE(viewport.get_artboard(context).is_nil());
  }

  TEST_CASE("visibility") {
    auto document = Document();
    auto board = add_artboard(document, Rect(100, 100, 400, 600), 200);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& context = tools.get_context();
    editor.get_selection().select(board);
    auto count = [&] (const CanvasOverlay& overlay, Color fill) {
      return std::count_if(overlay.m_shapes.begin(), overlay.m_shapes.end(),
        [&] (const auto& shape) {
          return shape.m_fill == fill && (shape.m_size.m_height == 14 ||
            shape.m_center.m_y == 299.5);
        });
    };
    auto blue = make_color(38, 128, 235);
    REQUIRE(count(tools.draw(), blue) == 60);
    tools.set_tool("rectangle");
    REQUIRE(count(tools.draw(), blue) == 60);
    tools.set_tool("select");
    context.set_zooming(true);
    REQUIRE(count(tools.draw(), blue) == 0);
    auto viewport = ArtboardViewport();
    REQUIRE(!viewport.hover(context, Point(90, 299)));
    context.set_zooming(false);
    auto overlay = CanvasOverlay();
    viewport.draw(context, overlay, board);
    auto faded = blue;
    faded.m_alpha = ArtboardViewport::FADED_OPACITY;
    REQUIRE(count(overlay, faded) == 2);
    tools.press(PointerEvent(Point(200, 99), Qt::LeftButton,
      Qt::LeftButton, Qt::NoModifier));
    tools.move(PointerEvent(Point(200, 150), Qt::NoButton, Qt::LeftButton,
      Qt::NoModifier));
    REQUIRE(count(tools.draw(), faded) == 2);
    tools.release(PointerEvent(Point(200, 150), Qt::LeftButton,
      Qt::NoButton, Qt::NoModifier));
    REQUIRE(count(tools.draw(), faded) == 0);
  }

  TEST_CASE("drag") {
    auto document = Document();
    auto board = add_artboard(document, Rect(100, 100, 400, 600), 200);
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    editor.get_selection().select(board);
    tools.move(make_event(Point(90, 299), Qt::NoButton, Qt::NoButton));
    REQUIRE(tools.get_cursor().m_kind == CursorKind::RESIZE);
    drag(tools, Point(90, 299), Point(90, 349.4));
    REQUIRE(get_viewport(document, board) == 250);
    REQUIRE(editor.get_history().get_undo_label() == "Viewport Height");
    REQUIRE(editor.get_history().get_undo_count() == 1);
    REQUIRE(editor.get_selection().get_nodes() == std::vector{board});
    drag(tools, Point(90, 349), Point(90, 2000));
    REQUIRE(get_viewport(document, board) == 600);
    REQUIRE(editor.get_history().get_undo_count() == 2);
    editor.undo();
    tools.set_view(make_scale(2, 2), 1, Size(1000, 800));
    drag(tools, Point(190, 699), Point(190, -2000));
    REQUIRE(get_viewport(document, board) == 1);
    editor.undo();
    tools.press(make_event(Point(190, 699), Qt::LeftButton, Qt::LeftButton));
    tools.move(make_event(Point(190, 719), Qt::NoButton, Qt::LeftButton));
    REQUIRE(get_viewport(document, board) == 260);
    tools.cancel();
    REQUIRE(get_viewport(document, board) == 250);
    REQUIRE(editor.get_history().get_undo_count() == 1);
  }
}
