#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <functional>
#include <optional>
#include <variant>
#include <vector>
#include <QBuffer>
#include <QImage>
#include <doctest/doctest.h>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/HeaderCommands.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Tools/ImageEditTool.hpp"
#include "Rellu/Tools/SmartGuides.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "../CommandsTests/Fixture.hpp"

using namespace Rellu;
using namespace Rellu::Tests;

namespace {
  PointerEvent make_event(Point position, Qt::MouseButton button,
      Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = {}) {
    return PointerEvent(position, button, buttons, modifiers);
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
    drag(tools, position, position);
    tools.double_click(make_event(position, Qt::LeftButton, Qt::LeftButton));
    tools.release(make_event(position, Qt::LeftButton, Qt::NoButton));
  }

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

  void require_near(Point actual, Point expected) {
    CAPTURE(actual);
    CAPTURE(expected);
    REQUIRE(std::abs(actual.m_x - expected.m_x) < 1e-9);
    REQUIRE(std::abs(actual.m_y - expected.m_y) < 1e-9);
  }

  void require_near(double actual, double expected) {
    REQUIRE(actual == doctest::Approx(expected));
  }

  struct Setup {
    Document m_document;
    NodeId m_artboard;
    NodeId m_photo;
    NodeId m_other;
    Editor m_editor;
    ToolManager m_tools;

    explicit Setup(ScaleBehavior behavior = ScaleBehavior::COVER,
        const Matrix& transform = make_translation(50, 50))
        : m_editor(m_document),
          m_tools(m_editor) {
      auto transaction = Transaction(m_document);
      auto artboard = Artboard();
      artboard.m_frame = Rect(100, 100, 600, 400);
      artboard.m_background = SolidFill(make_color(255, 255, 255));
      m_artboard =
        transaction.append(NodeId(), make_header("Board"), artboard);
      auto photo = make_rectangle_shape(100, 50);
      auto fill = ImageFill();
      fill.m_image = transaction.add_image(make_resource());
      fill.m_size = Size(200, 200);
      fill.m_scale_behavior = behavior;
      photo.m_style.m_fill = fill;
      m_photo =
        transaction.append(m_artboard, make_header("Photo", transform), photo);
      m_other = transaction.append(m_artboard,
        make_header("Other", make_translation(400, 300)),
        make_rectangle_shape(40, 40));
      transaction.commit();
      m_tools.set_view(Matrix(), 1, Size(1000, 800));
    }

    void edit(const NodeId& id) {
      m_editor.get_context().enclose(std::vector{id});
      m_editor.get_selection().select(id);
      REQUIRE(m_tools.key_press(KeyEvent(Qt::Key_Return, Qt::NoModifier)));
      REQUIRE(m_tools.get_tool_name() == "image_edit");
    }

    const ImageFill& get_fill(const NodeId& id) const {
      return std::get<ImageFill>(find_rendered_node(
        m_document, id)->get_shape()->m_style.m_fill);
    }

    const ImageFill& get_fill() const {
      return get_fill(m_photo);
    }

    std::optional<SelectionBox> get_box() {
      return dynamic_cast<ImageEditTool&>(m_tools.get_tool()).get_box(
        m_tools.get_context());
    }

    void type(int key, Qt::KeyboardModifiers modifiers = {}) {
      REQUIRE(m_tools.key_press(KeyEvent(key, modifiers)));
      m_tools.key_release(KeyEvent(key, modifiers));
    }
  };
}

TEST_SUITE("ImageEditTool") {
  TEST_CASE("start") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& document = setup.m_document;
    setup.edit(setup.m_photo);
    auto corners = setup.get_box()->get_corners();
    require_near(corners[0], Point(150, 125));
    require_near(corners[2], Point(250, 225));
    auto overlay = tools.draw();
    REQUIRE(overlay.m_drawing.size() == 2);
    auto require_fill = [&] (std::size_t index, double opacity, Point start,
        Point end) {
      auto& fill = std::get<FillCommand>(overlay.m_drawing[index]);
      auto bounds = get_bounds(transform(*fill.m_path, fill.m_transform));
      require_near(Point(bounds.m_x, bounds.m_y), start);
      require_near(Point(bounds.m_x + bounds.m_width,
        bounds.m_y + bounds.m_height), end);
      auto& paint = std::get<ImagePaint>(fill.m_paint);
      REQUIRE(paint.m_opacity == opacity);
      auto placement = fill.m_transform * paint.m_transform;
      require_near(placement.map(Point(0, 0)), Point(150, 125));
      require_near(placement.map(Point(4, 4)), Point(250, 225));
    };
    require_fill(0, 0.5, Point(150, 125), Point(250, 225));
    require_fill(1, 1, Point(150, 150), Point(250, 200));
    auto handles = std::count_if(overlay.m_shapes.begin(),
      overlay.m_shapes.end(), [] (const auto& shape) {
        return shape.m_size == Size(9, 9);
      });
    REQUIRE(handles == 8);
    setup.type(Qt::Key_Return);
    REQUIRE(tools.get_tool_name() == "image_edit");
    setup.type(Qt::Key_Escape);
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(setup.m_editor.get_selection().get_nodes() ==
      std::vector{setup.m_photo});
    double_click(tools, Point(200, 175));
    REQUIRE(tools.get_tool_name() == "image_edit");
    setup.type(Qt::Key_Escape);
    double_click(tools, Point(200, 151));
    REQUIRE(tools.get_tool_name() == "image_edit");
    setup.type(Qt::Key_Escape);
    auto edit = StrokeEdit();
    edit.m_width = 2;
    setup.m_editor.execute(std::make_unique<SetStrokeCommand>(
      std::vector{setup.m_photo}, edit));
    double_click(tools, Point(200, 151));
    REQUIRE(tools.get_tool_name() == "path_edit");
    REQUIRE(is_image_editable(document, setup.m_photo));
    REQUIRE(!is_image_editable(document, setup.m_other));
    REQUIRE(!is_image_editable(document, setup.m_artboard));
    setup.m_editor.execute(
      std::make_unique<SetLockCommand>(std::vector{setup.m_photo}, true));
    REQUIRE(!is_image_editable(document, setup.m_photo));
    setup.m_editor.undo();
    setup.m_editor.execute(std::make_unique<SetVisibilityCommand>(
      std::vector{setup.m_photo}, false));
    REQUIRE(!is_image_editable(document, setup.m_photo));
  }

  TEST_CASE("compound_operand") {
    auto setup = Setup();
    auto transaction = Transaction(setup.m_document);
    auto compound = setup.get_fill();
    auto shape = Shape();
    shape.m_geometry = CompoundShape(CompoundOperation::UNION,
      Shared(make_rectangle(Rect(0, 0, 100, 50))));
    shape.m_style.m_fill = compound;
    auto id = transaction.append(
      setup.m_artboard, make_header("Union"), std::move(shape));
    transaction.move(setup.m_photo, id, 0);
    transaction.commit();
    REQUIRE(is_image_editable(setup.m_document, id));
    REQUIRE(!is_image_editable(setup.m_document, setup.m_photo));
  }

  TEST_CASE("end") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& selection = setup.m_editor.get_selection();
    setup.edit(setup.m_photo);
    selection.select(setup.m_other);
    REQUIRE(tools.get_tool_name() == "select");
    setup.edit(setup.m_photo);
    setup.m_editor.execute(std::make_unique<TranslateCommand>(
      std::vector{setup.m_photo}, Point(5, 0), "Move"));
    REQUIRE(tools.get_tool_name() == "image_edit");
    tools.move(make_event(Point(200, 175), Qt::NoButton, Qt::NoButton));
    setup.m_editor.execute(std::make_unique<TranslateCommand>(
      std::vector{setup.m_photo}, Point(-5, 0), "Move"));
    REQUIRE(tools.get_tool_name() == "select");
    setup.edit(setup.m_photo);
    drag(tools, Point(520, 420), Point(560, 460));
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(selection.get_nodes() == std::vector{setup.m_other});
    REQUIRE(get_world_transform(setup.m_document, setup.m_other) ==
      make_translation(540, 440));
    setup.edit(setup.m_photo);
    drag(tools, Point(600, 150), Point(600, 150));
    REQUIRE(tools.get_tool_name() == "select");
    REQUIRE(selection.get_nodes().empty());
    setup.edit(setup.m_photo);
    tools.move(make_event(Point(200, 175), Qt::NoButton, Qt::NoButton));
    tools.set_tool("select");
    setup.m_editor.execute(std::make_unique<TranslateCommand>(
      std::vector{setup.m_photo}, Point(5, 0), "Move"));
    setup.edit(setup.m_photo);
    tools.move(make_event(Point(200, 175), Qt::NoButton, Qt::NoButton));
    REQUIRE(tools.get_tool_name() == "image_edit");
  }

  TEST_CASE("move") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& history = setup.m_editor.get_history();
    setup.edit(setup.m_photo);
    auto before = take_snapshot(setup.m_document);
    auto count = history.get_undo_count();
    drag(tools, Point(200, 175), Point(230, 187));
    require_near(setup.get_fill().m_offset, Point(0.3, 0.12));
    REQUIRE(setup.get_fill().m_scale == 1);
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(history.get_undo_label() == "Bitmap Fill Move");
    auto after = take_snapshot(setup.m_document);
    REQUIRE(tools.get_tool_name() == "image_edit");
    drag(tools, Point(230, 187), Point(203, 187));
    require_near(setup.get_fill().m_offset, Point(0, 0.12));
    REQUIRE(history.get_undo_count() == count + 2);
    REQUIRE(setup.m_editor.undo());
    REQUIRE(take_snapshot(setup.m_document) == after);
    REQUIRE(tools.get_tool_name() == "image_edit");
    drag(tools, Point(230, 187), Point(203, 187), Qt::ControlModifier);
    require_near(setup.get_fill().m_offset, Point(0.03, 0.12));
    REQUIRE(setup.m_editor.undo());
    REQUIRE(setup.m_editor.undo());
    REQUIRE(take_snapshot(setup.m_document) == before);
    REQUIRE(setup.m_editor.redo());
    REQUIRE(take_snapshot(setup.m_document) == after);
    REQUIRE(tools.get_tool_name() == "image_edit");
    tools.press(
      make_event(Point(230, 187), Qt::LeftButton, Qt::LeftButton));
    tools.move(make_event(Point(280, 220), Qt::NoButton, Qt::LeftButton));
    REQUIRE(take_snapshot(setup.m_document) != after);
    auto overlay = tools.draw();
    REQUIRE(std::none_of(overlay.m_shapes.begin(), overlay.m_shapes.end(),
      [] (const auto& shape) {
        return shape.m_size == Size(9, 9);
      }));
    setup.type(Qt::Key_Escape);
    REQUIRE(take_snapshot(setup.m_document) == after);
    REQUIRE(tools.get_tool_name() == "image_edit");
  }

  TEST_CASE("resize_covering_image") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    setup.edit(setup.m_photo);
    auto resize = [&] (Point from, Point to, Qt::KeyboardModifiers modifiers) {
      drag(tools, from, to, modifiers);
      auto fill = setup.get_fill();
      REQUIRE(setup.m_editor.get_history().get_undo_label() ==
        "Bitmap Fill Resize");
      REQUIRE(setup.m_editor.undo());
      return fill;
    };
    auto fill = resize(Point(250, 225), Point(300, 290), {});
    require_near(fill.m_scale, 1.5);
    require_near(fill.m_offset, Point(0.25, 0.25));
    REQUIRE(fill.m_horizontal_scale == 1);
    fill = resize(Point(250, 225), Point(275, 250), Qt::AltModifier);
    require_near(fill.m_scale, 1.5);
    require_near(fill.m_offset, Point(0, 0));
    fill = resize(Point(250, 175), Point(300, 175), {});
    require_near(fill.m_scale, 1.5);
    require_near(fill.m_offset, Point(0.25, 0));
    fill = resize(Point(250, 175), Point(260, 265), {});
    require_near(fill.m_scale, 1.8);
    require_near(fill.m_offset, Point(0.4, 0));
    fill = resize(Point(250, 175), Point(260, 265), Qt::AltModifier);
    require_near(fill.m_scale, 1.8);
    require_near(fill.m_offset, Point(0, 0));
    fill = resize(Point(250, 175), Point(140, 265), {});
    require_near(fill.m_scale, 1.8);
    require_near(fill.m_offset, Point(-1.4, 0));
    REQUIRE(fill.m_is_flipped_horizontally);
    REQUIRE(!fill.m_is_flipped_vertically);
    fill = resize(Point(200, 125), Point(275, 110), {});
    require_near(fill.m_scale, 1.5);
    require_near(fill.m_offset, Point(0, -0.25));
    fill = resize(Point(250, 225), Point(100, 75), {});
    require_near(fill.m_scale, 0.5);
    require_near(fill.m_offset, Point(-0.75, -0.75));
    REQUIRE(fill.m_is_flipped_horizontally);
    REQUIRE(fill.m_is_flipped_vertically);
    fill = resize(Point(250, 225), Point(198, 173), {});
    require_near(fill.m_scale, 0.5);
    require_near(fill.m_offset, Point(-0.25, -0.25));
  }

  TEST_CASE("resize_stretched_image") {
    auto setup = Setup(ScaleBehavior::FILL);
    auto& tools = setup.m_tools;
    setup.edit(setup.m_photo);
    auto resize = [&] (Point from, Point to, Qt::KeyboardModifiers modifiers) {
      drag(tools, from, to, modifiers);
      auto fill = setup.get_fill();
      REQUIRE(setup.m_editor.undo());
      return fill;
    };
    auto fill = resize(Point(250, 175), Point(300, 190), {});
    require_near(fill.m_horizontal_scale, 1.5);
    require_near(fill.m_vertical_scale, 1);
    REQUIRE(fill.m_scale == 1);
    require_near(fill.m_offset, Point(0.25, 0));
    fill = resize(Point(250, 175), Point(300, 175), Qt::ShiftModifier);
    require_near(fill.m_horizontal_scale, 1.5);
    require_near(fill.m_vertical_scale, 1.5);
    require_near(fill.m_offset, Point(0.25, 0));
    fill = resize(Point(250, 175), Point(260, 220), Qt::ShiftModifier);
    require_near(fill.m_horizontal_scale, 1.8);
    require_near(fill.m_vertical_scale, 1.8);
    require_near(fill.m_offset, Point(0.4, 0));
    fill = resize(Point(150, 150), Point(120, 130), {});
    require_near(fill.m_horizontal_scale, 1.3);
    require_near(fill.m_vertical_scale, 1.4);
    require_near(fill.m_offset, Point(-0.15, -0.2));
    fill = resize(Point(200, 150), Point(200, 230), {});
    require_near(fill.m_vertical_scale, 0.6);
    REQUIRE(fill.m_is_flipped_vertically);
    REQUIRE(!fill.m_is_flipped_horizontally);
    fill = resize(Point(250, 175), Point(150, 175), {});
    require_near(fill.m_horizontal_scale, ImageEditTool::MINIMUM_SCALE);
    setup.m_editor.execute(std::make_unique<SetAspectLockCommand>(
      std::vector{setup.m_photo}, true));
    setup.edit(setup.m_photo);
    fill = resize(Point(250, 175), Point(300, 175), {});
    require_near(fill.m_vertical_scale, 1.5);
  }

  TEST_CASE("nudge") {
    auto setup = Setup();
    setup.edit(setup.m_photo);
    auto& history = setup.m_editor.get_history();
    auto count = history.get_undo_count();
    setup.type(Qt::Key_Right);
    setup.type(Qt::Key_Right);
    require_near(setup.get_fill().m_offset, Point(0.02, 0));
    REQUIRE(history.get_undo_count() == count + 1);
    REQUIRE(history.get_undo_label() == "Nudge Right");
    setup.type(Qt::Key_Up, Qt::ShiftModifier);
    require_near(setup.get_fill().m_offset, Point(0.02, -0.1));
    REQUIRE(get_world_transform(setup.m_document, setup.m_photo) ==
      make_translation(150, 150));
    setup.type(Qt::Key_Escape);
    require_near(setup.get_fill().m_offset, Point(0.02, -0.1));
    setup.type(Qt::Key_Right);
    REQUIRE(get_world_transform(setup.m_document, setup.m_photo) ==
      make_translation(151, 150));
  }

  TEST_CASE("nudge_guides") {
    auto setup = Setup();
    auto& context = setup.m_tools.get_context();
    auto& guides = dynamic_cast<SmartGuides&>(context.get_snap_service());
    auto tasks = std::vector<std::function<void ()>>();
    context.set_scheduler([&] (auto milliseconds, auto task) {
      REQUIRE(milliseconds == ImageEditTool::NUDGE_DISPLAY_DELAY);
      tasks.push_back(task);
    });
    setup.edit(setup.m_photo);
    setup.type(Qt::Key_Right);
    REQUIRE(guides.get_lines() ==
      std::vector{GuideLine(Point(150, 175), Point(251, 175))});
    require_near(setup.get_fill().m_offset, Point(0.01, 0));
    setup.type(Qt::Key_Up);
    REQUIRE(guides.get_lines().empty());
    setup.type(Qt::Key_Left);
    REQUIRE(guides.get_lines().size() == 3);
    require_near(setup.get_fill().m_offset, Point(0, -0.01));
    REQUIRE(tasks.size() == 3);
    tasks[0]();
    REQUIRE(guides.get_lines().size() == 3);
    tasks[2]();
    REQUIRE(guides.get_lines().empty());
    setup.type(Qt::Key_Down);
    REQUIRE(guides.get_lines().size() == 4);
    setup.m_tools.press(
      make_event(Point(200, 175), Qt::LeftButton, Qt::LeftButton));
    REQUIRE(guides.get_lines().empty());
    tasks[3]();
    setup.m_tools.move(
      make_event(Point(210, 177), Qt::NoButton, Qt::LeftButton));
    REQUIRE(guides.get_lines().size() == 1);
    setup.m_tools.release(
      make_event(Point(210, 177), Qt::LeftButton, Qt::NoButton));
    REQUIRE(guides.get_lines().empty());
    REQUIRE(setup.m_editor.undo());
    setup.type(Qt::Key_Down);
    setup.type(Qt::Key_Up);
    REQUIRE(guides.get_lines().size() == 4);
    setup.type(Qt::Key_Escape);
    REQUIRE(guides.get_lines().empty());
  }

  TEST_CASE("rotated_shape") {
    auto setup = Setup(ScaleBehavior::COVER,
      make_translation(200, 100) * make_rotation(std::acos(-1.0) / 2));
    auto& tools = setup.m_tools;
    setup.edit(setup.m_photo);
    require_near(setup.get_box()->get_corners()[0], Point(325, 200));
    require_near(setup.get_box()->get_corners()[2], Point(225, 300));
    setup.type(Qt::Key_Right);
    require_near(setup.get_fill().m_offset, Point(0, -0.01));
    REQUIRE(setup.m_editor.undo());
    drag(tools, Point(275, 250), Point(287, 280));
    require_near(setup.get_fill().m_offset, Point(0.3, -0.12));
    REQUIRE(setup.m_editor.undo());
    drag(tools, Point(225, 300), Point(175, 350));
    require_near(setup.get_fill().m_scale, 1.5);
    require_near(setup.get_fill().m_offset, Point(0.25, 0.25));
  }

  TEST_CASE("component") {
    auto setup = Setup();
    auto& tools = setup.m_tools;
    auto& document = setup.m_document;
    auto& editor = setup.m_editor;
    auto component = static_cast<const MakeComponentCommand&>(*editor.execute(
      std::make_unique<MakeComponentCommand>(
        std::vector{setup.m_photo, setup.m_other}))).get_component();
    auto insert = [&] {
      return static_cast<const InsertInstanceCommand&>(*editor.execute(
        std::make_unique<InsertInstanceCommand>(component, setup.m_artboard,
          make_translation(50, 200)))).get_instance();
    };
    auto copy = document.get_children(insert()).front();
    auto other = document.get_children(insert()).front();
    REQUIRE(document.get(copy).get_reference());
    setup.edit(setup.m_photo);
    drag(tools, Point(200, 175), Point(230, 187));
    require_near(setup.get_fill().m_offset, Point(0.3, 0.12));
    require_near(setup.get_fill(copy).m_offset, Point(0.3, 0.12));
    auto before = take_snapshot(document);
    setup.edit(copy);
    auto center = setup.get_box()->get_center();
    drag(tools, center, center + Point(20, 8));
    require_near(setup.get_fill(copy).m_offset, Point(0.5, 0.2));
    require_near(setup.get_fill().m_offset, Point(0.3, 0.12));
    require_near(setup.get_fill(other).m_offset, Point(0.3, 0.12));
    REQUIRE(tools.get_tool_name() == "image_edit");
    auto after = take_snapshot(document);
    REQUIRE(editor.undo());
    REQUIRE(take_snapshot(document) == before);
    REQUIRE(editor.redo());
    REQUIRE(take_snapshot(document) == after);
    setup.edit(setup.m_photo);
    setup.type(Qt::Key_Left, Qt::ShiftModifier);
    require_near(setup.get_fill().m_offset, Point(0.2, 0.12));
    require_near(setup.get_fill(copy).m_offset, Point(0.5, 0.2));
    require_near(setup.get_fill(other).m_offset, Point(0.2, 0.12));
  }

  TEST_CASE("repeat_grid") {
    auto setup = Setup();
    auto& document = setup.m_document;
    auto& editor = setup.m_editor;
    auto grid = static_cast<const RepeatGridCommand&>(*editor.execute(
      std::make_unique<RepeatGridCommand>(
        std::vector{setup.m_photo}))).get_grid();
    editor.execute(
      std::make_unique<ResizeRepeatGridCommand>(grid, Size(350, 50)));
    auto cells = document.get_children(grid);
    REQUIRE(cells.size() >= 3);
    auto get_photo = [&] (const NodeId& cell) {
      return document.get_children(cell).front();
    };
    auto before = take_snapshot(document);
    auto photo = get_photo(cells[1]);
    setup.edit(photo);
    auto center = setup.get_box()->get_center();
    drag(setup.m_tools, center, center + Point(30, 12));
    for(auto& cell : cells) {
      require_near(setup.get_fill(get_photo(cell)).m_offset,
        Point(0.3, 0.12));
    }
    REQUIRE(editor.undo());
    REQUIRE(take_snapshot(document) == before);
  }
}
