#include <memory>
#include <doctest/doctest.h>
#include "Rellu/Geometry/Shapes.hpp"
#include "Rellu/Tools/FileDrops.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

TEST_SUITE("FileDrops") {
  TEST_CASE("targets") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(100, 100, 600, 400);
    auto board = transaction.append(NodeId(), make_header("Board"), artboard);
    auto rectangle = transaction.append(board,
      make_header("Rectangle", make_translation(50, 50)),
      make_rectangle_shape(60, 60));
    auto text = make_text(u"Label");
    text.m_frame = AreaFrame(Size(80, 20));
    auto label = transaction.append(
      board, make_header("Label", make_translation(200, 50)), text);
    auto line = Shape();
    line.m_geometry = LineShape(Point(0, 0), Point(100, 0));
    transaction.append(
      board, make_header("Line", make_translation(50, 300)), line);
    auto compound = Shape();
    compound.m_geometry = CompoundShape(
      CompoundOperation::UNION, Shared(make_rectangle(Rect(0, 0, 40, 40))));
    compound.m_style.m_fill = SolidFill(make_color(0, 0, 0));
    auto union_id = transaction.append(board,
      make_header("Union", make_translation(400, 50)), compound);
    transaction.append(
      union_id, make_header("Operand"), make_rectangle_shape(40, 40));
    auto locked = make_header("Locked", make_translation(400, 250));
    locked.m_is_locked = true;
    transaction.append(board, locked, make_rectangle_shape(40, 40));
    transaction.commit();
    auto editor = Editor(document);
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto& context = tools.get_context();
    REQUIRE(find_file_drop_target(context, FileDropKind::IMAGE,
      Point(180, 180)) == rectangle);
    REQUIRE(find_file_drop_target(context, FileDropKind::TEXT,
      Point(180, 180)).is_nil());
    REQUIRE(find_file_drop_target(context, FileDropKind::TEXT,
      Point(320, 160)) == label);
    REQUIRE(find_file_drop_target(context, FileDropKind::IMAGE,
      Point(320, 160)).is_nil());
    REQUIRE(find_file_drop_target(context, FileDropKind::IMAGE,
      Point(200, 400)).is_nil());
    REQUIRE(find_file_drop_target(context, FileDropKind::IMAGE,
      Point(520, 170)) == union_id);
    REQUIRE(find_file_drop_target(context, FileDropKind::IMAGE,
      Point(520, 370)).is_nil());
    REQUIRE(find_file_drop_artboard(context, Point(150, 150)) == board);
    REQUIRE(find_file_drop_artboard(context, Point(50, 50)).is_nil());
  }
}
