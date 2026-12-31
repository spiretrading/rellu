#include <cmath>
#include <cstddef>
#include <cstring>
#include <variant>
#include <vector>
#include <QBuffer>
#include <QImage>
#include <doctest/doctest.h>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Io/XdImporters.hpp"
#include "Rellu/Io/XdPackage.hpp"
#include "Rellu/Io/XdWriter.hpp"
#include "Rellu/Model/DocumentComparison.hpp"
#include "Rellu/Tools/ImageEditTool.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "TestDocument.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  ImageResource make_resource() {
    auto image = QImage(QSize(4, 4), QImage::Format_RGBA8888);
    image.fill(QColor(10, 20, 30));
    auto bytes = QByteArray();
    auto buffer = QBuffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    auto data = std::vector<std::byte>(bytes.size());
    std::memcpy(data.data(), bytes.constData(), bytes.size());
    auto resource = ImageResource();
    resource.m_id = generate_node_id();
    resource.m_media_type = "image/png";
    resource.m_data = Shared(std::move(data));
    return resource;
  }

  NodeId add_photo(Transaction& transaction, const NodeId& parent,
      const ImageId& image, Point position, ScaleBehavior behavior) {
    auto header = make_header("Photo");
    header.m_transform = make_translation(position.m_x, position.m_y);
    auto shape = make_rectangle_shape(100, 50);
    auto fill = ImageFill();
    fill.m_image = image;
    fill.m_size = Size(4, 4);
    fill.m_scale_behavior = behavior;
    shape.m_style.m_fill = fill;
    return transaction.append(parent, header, shape);
  }

  const ImageFill& get_fill(const Document& document, const NodeId& id) {
    return std::get<ImageFill>(
      find_rendered_node(document, id)->get_shape()->m_style.m_fill);
  }
}

TEST_SUITE("ImageEditing") {
  TEST_CASE("saving") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = Artboard();
    artboard.m_frame = Rect(0, 0, 800, 600);
    artboard.m_background = SolidFill(make_color(255, 255, 255));
    auto board = transaction.append(NodeId(), make_header("Board"), artboard);
    auto image = transaction.add_image(make_resource());
    auto covered = add_photo(
      transaction, board, image, Point(20, 60), ScaleBehavior::COVER);
    auto stretched = add_photo(
      transaction, board, image, Point(300, 60), ScaleBehavior::FILL);
    auto main = add_photo(
      transaction, board, image, Point(20, 300), ScaleBehavior::COVER);
    auto repeated = add_photo(
      transaction, board, image, Point(300, 300), ScaleBehavior::COVER);
    transaction.commit();
    auto editor = Editor(document);
    auto component = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(std::vector{main}))).
        get_component();
    auto instance = static_cast<const InsertInstanceCommand&>(*editor.execute(
      std::make_unique<InsertInstanceCommand>(
        component, board, make_translation(20, 450)))).get_instance();
    auto copy = document.get_children(instance).front();
    auto grid = static_cast<const RepeatGridCommand&>(*editor.execute(
      std::make_unique<RepeatGridCommand>(std::vector{repeated}))).get_grid();
    editor.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(300, 50)));
    auto cells = document.get_children(grid);
    REQUIRE(cells.size() > 1);
    auto cell = document.get_children(cells.back()).front();
    auto tools = ToolManager(editor);
    tools.set_view(Matrix(), 1, Size(1000, 800));
    auto edit = [&] (const NodeId& id, Handle handle, Point delta) {
      editor.get_context().enclose(std::vector{id});
      editor.get_selection().select(id);
      REQUIRE(tools.key_press(KeyEvent(Qt::Key_Return, Qt::NoModifier)));
      auto box = dynamic_cast<ImageEditTool&>(tools.get_tool()).get_box(
        tools.get_context());
      auto drag = [&] (Point start) {
        tools.press(PointerEvent(
          start, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
        tools.move(PointerEvent(
          start + delta, Qt::NoButton, Qt::LeftButton, Qt::ControlModifier));
        tools.release(PointerEvent(
          start + delta, Qt::LeftButton, Qt::NoButton, Qt::ControlModifier));
      };
      drag(box->get_center());
      REQUIRE(editor.get_history().get_undo_label() == "Bitmap Fill Move");
      box = dynamic_cast<ImageEditTool&>(tools.get_tool()).get_box(
        tools.get_context());
      drag(box->m_transform.map(box->get_point(handle)));
      REQUIRE(editor.get_history().get_undo_label() == "Bitmap Fill Resize");
      REQUIRE(tools.key_press(KeyEvent(Qt::Key_Escape, Qt::NoModifier)));
      REQUIRE(tools.get_tool_name() == "select");
    };
    edit(covered, Handle::BOTTOM_RIGHT, Point(30, 40));
    edit(stretched, Handle::RIGHT, Point(-120, 11));
    edit(copy, Handle::BOTTOM_RIGHT, Point(13, 17));
    edit(cell, Handle::TOP_LEFT, Point(-9, -21));
    REQUIRE(get_fill(document, covered).m_offset.m_x > 0.3);
    REQUIRE(get_fill(document, stretched).m_is_flipped_horizontally);
    REQUIRE(get_fill(document, main).m_offset == Point(0, 0));
    REQUIRE(get_fill(document, copy).m_offset.m_x != 0);
    auto reopened = Document();
    auto report = import_xd(XdPackage(write_xd(document)), reopened);
    REQUIRE(report.m_warnings.empty());
    auto require_kept = [&] (const NodeId& before, const NodeId& after) {
      auto& expected = get_fill(document, before);
      auto& actual = get_fill(reopened, after);
      REQUIRE(actual.m_offset == expected.m_offset);
      REQUIRE(actual.m_scale == expected.m_scale);
      REQUIRE(actual.m_horizontal_scale == expected.m_horizontal_scale);
      REQUIRE(actual.m_vertical_scale == expected.m_vertical_scale);
      REQUIRE(actual.m_is_flipped_horizontally ==
        expected.m_is_flipped_horizontally);
      REQUIRE(actual.m_is_flipped_vertically ==
        expected.m_is_flipped_vertically);
    };
    require_kept(covered, covered);
    require_kept(stretched, stretched);
    require_kept(main, main);
    require_kept(copy, reopened.get_children(instance).front());
    auto reopened_cells = reopened.get_children(grid);
    REQUIRE(reopened_cells.size() == cells.size());
    for(auto i = std::size_t(0); i != cells.size(); ++i) {
      auto photo = document.get_children(cells[i]).front();
      REQUIRE(get_fill(document, photo).m_offset ==
        get_fill(document, cell).m_offset);
      require_kept(photo, reopened.get_children(reopened_cells[i]).front());
    }
  }
}
