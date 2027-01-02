#include <array>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#include <QBuffer>
#include <QImage>
#include <doctest/doctest.h>
#include "Rellu/Model/Transaction.hpp"
#include "Rellu/Rendering/CanvasRenderer.hpp"
#include "Rellu/Rendering/OffscreenRenderer.hpp"
#include "Rellu/Scene/Scene.hpp"

using namespace Rellu;

namespace {
  const auto TOLERANCE = 1.0 / 32;

  NodeHeader make_header(const Matrix& transform = Matrix()) {
    auto header = NodeHeader();
    header.m_transform = transform;
    return header;
  }

  Shape make_shape(const Rect& bounds, Color color) {
    auto shape = Shape();
    shape.m_geometry = RectangleShape(bounds);
    shape.m_style.m_fill = SolidFill(color);
    return shape;
  }

  Artboard make_artboard(const Rect& frame) {
    auto artboard = Artboard();
    artboard.m_frame = frame;
    artboard.m_background = SolidFill(make_color(255, 255, 255));
    return artboard;
  }

  Text make_text(const std::u16string& content) {
    auto text = Text();
    text.m_content = Shared(content);
    text.m_base_style.m_font = Font("Arial", "Regular", "ArialMT", 16);
    text.m_base_style.m_color = make_color(0, 0, 0);
    return text;
  }

  bool is_equal(const Paint& left, const Paint& right) {
    if(left.index() != right.index()) {
      return false;
    } else if(auto solid = std::get_if<SolidPaint>(&left)) {
      return solid->m_color == std::get<SolidPaint>(right).m_color;
    } else if(auto gradient = std::get_if<GradientPaint>(&left)) {
      auto& other = std::get<GradientPaint>(right);
      return gradient->m_geometry == other.m_geometry &&
        gradient->m_stops == other.m_stops &&
        gradient->m_transform == other.m_transform &&
        gradient->m_projection == other.m_projection;
    }
    auto& image = std::get<ImagePaint>(left);
    auto& other = std::get<ImagePaint>(right);
    return (image.m_image == other.m_image || (image.m_image &&
      other.m_image && image.m_image->get_image() &&
      other.m_image->get_image() &&
      *image.m_image->get_image() == *other.m_image->get_image())) &&
      image.m_transform == other.m_transform &&
      image.m_opacity == other.m_opacity &&
      image.m_projection == other.m_projection;
  }

  bool is_equal(const DrawCommand& left, const DrawCommand& right) {
    if(left.index() != right.index()) {
      return false;
    } else if(auto fill = std::get_if<FillCommand>(&left)) {
      auto& other = std::get<FillCommand>(right);
      return *fill->m_path == *other.m_path &&
        fill->m_transform == other.m_transform &&
        is_equal(fill->m_paint, other.m_paint) &&
        fill->m_clip == other.m_clip;
    } else if(auto layer = std::get_if<BeginLayerCommand>(&left)) {
      auto& other = std::get<BeginLayerCommand>(right);
      return layer->m_opacity == other.m_opacity &&
        layer->m_blend_mode == other.m_blend_mode &&
        static_cast<bool>(layer->m_mask) ==
          static_cast<bool>(other.m_mask) &&
        (!layer->m_mask || (*layer->m_mask->m_path ==
          *other.m_mask->m_path &&
          layer->m_mask->m_transform == other.m_mask->m_transform)) &&
        layer->m_inner_shadows.size() == other.m_inner_shadows.size() &&
        layer->m_drop_shadows.size() == other.m_drop_shadows.size() &&
        layer->m_blur == other.m_blur && layer->m_clip == other.m_clip;
    } else if(auto blur = std::get_if<BackdropBlurCommand>(&left)) {
      auto& other = std::get<BackdropBlurCommand>(right);
      return *blur->m_path == *other.m_path &&
        blur->m_transform == other.m_transform &&
        blur->m_radius == other.m_radius &&
        blur->m_brightness == other.m_brightness &&
        blur->m_clip == other.m_clip;
    }
    return true;
  }

  bool is_equal(const DrawList& left, const DrawList& right) {
    if(left.size() != right.size()) {
      return false;
    }
    for(auto i = std::size_t(0); i != left.size(); ++i) {
      if(!is_equal(left[i], right[i])) {
        return false;
      }
    }
    return true;
  }

  DrawList flatten(const Scene& scene) {
    auto list = DrawList();
    for(auto& fragment : scene.get_drawing()->get_lists()) {
      list.insert(list.end(), fragment->begin(), fragment->end());
    }
    return list;
  }

  bool is_equal(const Scene& scene, const DrawList& list) {
    auto i = std::size_t(0);
    for(auto& fragment : scene.get_drawing()->get_lists()) {
      for(auto& command : *fragment) {
        if(i == list.size() || !is_equal(command, list[i])) {
          return false;
        }
        ++i;
      }
    }
    return i == list.size();
  }

  bool is_rebuilt_equal(const Document& document, const Scene& scene) {
    auto builder = SceneBuilder(document, scene.get_tolerance());
    return is_equal(scene, builder.build());
  }

  class Rebuilder {
    public:
      Rebuilder(const Document& document, const Scene& scene)
        : m_document(&document),
          m_scene(&scene) {}

      bool is_rebuilt_equal() {
        auto position = m_document->get_undo_count();
        m_lists.resize(position);
        m_lists.push_back(build());
        return is_equal(*m_scene, *m_lists.back());
      }

      bool is_restored_equal() {
        auto position = m_document->get_undo_count();
        if(position >= m_lists.size()) {
          m_lists.resize(position + 1);
        }
        auto& list = m_lists[position];
        if(!list) {
          list = build();
        }
        return is_equal(*m_scene, *list);
      }

    private:
      const Document* m_document;
      const Scene* m_scene;
      std::vector<std::optional<DrawList>> m_lists;

      DrawList build() const {
        return SceneBuilder(*m_document, m_scene->get_tolerance()).build();
      }
  };

  bool is_touching(const std::vector<DrawRegion>& regions, const Rect& rect) {
    for(auto& region : regions) {
      if(inflate(region.m_bounds, 1).intersects(rect)) {
        return true;
      }
    }
    return false;
  }

  constexpr auto CELL_COUNT = 520;
  constexpr auto COLUMN_COUNT = 26;

  struct Sample {
    NodeId m_master;
    NodeId m_icon;
    NodeId m_artboard;
    NodeId m_content;
    NodeId m_grid;
    NodeId m_masked;
    NodeId m_faded;
    NodeId m_scroll;
    NodeId m_rotated;
    NodeId m_tilted;
    NodeId m_isolated;
    NodeId m_instances;
    NodeId m_overridden;
    NodeId m_text;
    NodeId m_small;
  };

  Rect get_cell(int index) {
    return Rect(10 * (index % COLUMN_COUNT), 10 * (index / COLUMN_COUNT), 8,
      8);
  }

  Shape make_cell(int index) {
    auto shape = make_shape(Rect(0, 0, 8, 8),
      make_color(index % 256, (7 * index) % 256, (13 * index) % 256));
    if(index % 50 == 0) {
      shape.m_geometry = EllipseShape(Point(4, 4), 4, 4);
      shape.m_style.m_stroke = Stroke(make_color(0, 0, 0), 1);
    }
    return shape;
  }

  void add_cells(Transaction& transaction, const NodeId& parent, int count) {
    for(auto i = 0; i != count; ++i) {
      auto cell = get_cell(i);
      transaction.append(parent,
        make_header(make_translation(cell.m_x, cell.m_y)), make_cell(i));
    }
  }

  Sample make_sample(Document& document) {
    auto sample = Sample();
    auto transaction = Transaction(document);
    sample.m_master = transaction.insert_root(make_header(), Group());
    sample.m_icon = transaction.append(sample.m_master, make_header(),
      Group());
    transaction.append(sample.m_icon, make_header(make_translation(1, 1)),
      make_shape(Rect(0, 0, 4, 4), make_color(255, 0, 0)));
    transaction.append(sample.m_icon, make_header(make_translation(5, 1)),
      make_cell(0));
    sample.m_artboard = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 2000, 2000)));
    sample.m_content =
      transaction.append(sample.m_artboard, make_header(), Group());
    sample.m_grid = transaction.append(
      sample.m_content, make_header(make_translation(10, 10)), Group());
    add_cells(transaction, sample.m_grid, CELL_COUNT);
    auto masked = Group();
    masked.m_mask = Mask(std::vector<MaskShape>(
      {MaskShape(Matrix(), EllipseShape(Point(130, 100), 130, 100))}));
    sample.m_masked = transaction.append(
      sample.m_content, make_header(make_translation(500, 10)), masked);
    add_cells(transaction, sample.m_masked, CELL_COUNT);
    auto faded = make_header(make_translation(1000, 10));
    faded.m_opacity = 0.5;
    sample.m_faded = transaction.append(sample.m_content, faded, Group());
    add_cells(transaction, sample.m_faded, CELL_COUNT);
    auto scroll = Group();
    scroll.m_scroll_group =
      ScrollGroup(ScrollDirection::VERTICAL, Size(260, 100), Point(0, 50));
    sample.m_scroll = transaction.append(
      sample.m_content, make_header(make_translation(10, 500)), scroll);
    add_cells(transaction, sample.m_scroll, CELL_COUNT);
    sample.m_rotated = transaction.append(sample.m_content,
      make_header(make_translation(600, 500) * make_rotation(0.3)), scroll);
    add_cells(transaction, sample.m_rotated, CELL_COUNT);
    auto tilted = make_header(make_translation(1000, 500));
    auto& transform = tilted.m_transform_3d.emplace();
    transform.m_matrix = std::array<double, 16>(
      {1, 0, 0, 10, 0, 0.9, 0.4, 20, 0, -0.4, 0.9, 8, 0, 0, 0, 1});
    transform.m_perspective_center = Point(130, 100);
    sample.m_tilted = transaction.append(sample.m_content, tilted, Group());
    add_cells(transaction, sample.m_tilted, CELL_COUNT);
    auto isolated = make_header(make_translation(10, 1000));
    isolated.m_is_isolated = true;
    sample.m_isolated =
      transaction.append(sample.m_content, isolated, Group());
    add_cells(transaction, sample.m_isolated, CELL_COUNT);
    auto multiply = make_header(make_translation(20, 20));
    multiply.m_blend_mode = BlendMode::MULTIPLY;
    transaction.append(sample.m_isolated, multiply,
      make_shape(Rect(0, 0, 50, 50), make_color(0, 128, 255)));
    sample.m_instances = transaction.append(
      sample.m_content, make_header(make_translation(500, 1000)), Group());
    for(auto i = 0; i != CELL_COUNT; ++i) {
      auto cell = get_cell(i);
      transaction.append(sample.m_instances,
        make_header(make_translation(cell.m_x, cell.m_y)),
        Reference(sample.m_icon));
    }
    auto overridden = Reference(sample.m_icon);
    overridden.m_has_children = true;
    sample.m_overridden = transaction.append(sample.m_content,
      make_header(make_translation(1000, 1000)), overridden);
    add_cells(transaction, sample.m_overridden, CELL_COUNT);
    auto shadowed = make_cell(1);
    shadowed.m_style.m_effects.push_back(
      DropShadow(Point(0, 3), 2, make_color(0, 0, 0, 0.5), true));
    shadowed.m_style.m_effects.push_back(
      InnerShadow(Point(1, 1), 1, make_color(0, 0, 0, 0.5), true));
    transaction.append(sample.m_grid, make_header(make_translation(0, 300)),
      shadowed);
    sample.m_text = transaction.append(sample.m_content,
      make_header(make_translation(1500, 1500)), make_text(u"Text"));
    sample.m_small = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(2100, 0, 100, 100)));
    transaction.append(sample.m_small, make_header(make_translation(10, 10)),
      make_cell(2));
    transaction.commit();
    return sample;
  }

  void displace(Document& document, const NodeId& id, Point offset) {
    auto header = document.get(id).m_header;
    header.m_transform =
      make_translation(offset.m_x, offset.m_y) * header.m_transform;
    auto transaction = Transaction(document);
    transaction.replace_header(header);
    transaction.commit();
  }

  void recolor(Document& document, const NodeId& id, Color color) {
    auto shape = *document.get(id).get_shape();
    shape.m_style.m_fill = SolidFill(color);
    auto transaction = Transaction(document);
    transaction.replace_payload(id, shape);
    transaction.commit();
  }

  const NodeId& get_child(
      const Document& document, const NodeId& id, std::size_t index) {
    return document.get(id).m_children.at(index);
  }

  ImageResource make_resource(const ImageId& id) {
    auto image = QImage(QSize(4, 2), QImage::Format_RGBA8888);
    image.fill(QColor(10, 20, 30));
    auto bytes = QByteArray();
    auto buffer = QBuffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    auto data = std::vector<std::byte>(bytes.size());
    std::memcpy(data.data(), bytes.constData(), bytes.size());
    auto resource = ImageResource();
    resource.m_id = id;
    resource.m_media_type = "image/png";
    resource.m_data = Shared(std::move(data));
    return resource;
  }

  bool has_image(const Scene& scene) {
    for(auto& command : flatten(scene)) {
      if(auto fill = std::get_if<FillCommand>(&command)) {
        if(std::holds_alternative<ImagePaint>(fill->m_paint)) {
          return true;
        }
      }
    }
    return false;
  }

  std::unordered_set<const DrawList*> get_lists(const Scene& scene) {
    auto lists = std::unordered_set<const DrawList*>();
    for(auto& list : scene.get_drawing()->get_lists()) {
      lists.insert(list.get());
    }
    return lists;
  }

  std::size_t count_new(const Scene& scene,
      const std::unordered_set<const DrawList*>& previous) {
    auto count = std::size_t(0);
    for(auto& list : scene.get_drawing()->get_lists()) {
      if(!previous.contains(list.get())) {
        ++count;
      }
    }
    return count;
  }
}

TEST_SUITE("Scene") {
  TEST_CASE("build") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto first = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    transaction.append(first, make_header(make_translation(10, 10)),
      make_shape(Rect(0, 0, 20, 20), make_color(255, 0, 0)));
    transaction.append(NodeId(), make_header(make_translation(200, 0)),
      make_shape(Rect(0, 0, 30, 30), make_color(0, 0, 255)));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    REQUIRE(!scene.is_current());
    scene.update();
    REQUIRE(scene.is_current());
    REQUIRE(scene.get_drawing()->get_lists().size() == 2);
    REQUIRE(is_rebuilt_equal(document, scene));
    REQUIRE(scene.get_drawing()->get_bounds() == Rect(0, 0, 230, 100));
    REQUIRE(scene.update().empty());
  }

  TEST_CASE("ghosts") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto loose = transaction.append(NodeId(),
      make_header(make_translation(-50, 0)),
      make_shape(Rect(0, 0, 20, 20), make_color(0, 0, 255)));
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    auto shape = transaction.append(board,
      make_header(make_translation(90, 10)),
      make_shape(Rect(0, 0, 20, 20), make_color(255, 0, 0)));
    auto inner = transaction.append(board,
      make_header(make_translation(10, 10)),
      make_shape(Rect(0, 0, 20, 20), make_color(0, 255, 0)));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto lists = scene.get_drawing()->get_lists();
    REQUIRE(lists.size() == 2);
    scene.set_ghosts({inner});
    REQUIRE(scene.update().empty());
    REQUIRE(scene.get_drawing()->get_lists() == lists);
    scene.set_ghosts({shape, board, loose, inner});
    REQUIRE(!scene.is_current());
    auto damage = scene.update();
    REQUIRE(is_touching(damage, Rect(100, 10, 10, 20)));
    auto& ghosted = scene.get_drawing()->get_lists();
    REQUIRE(ghosted.size() == 3);
    REQUIRE(ghosted[0] == lists[0]);
    REQUIRE(ghosted[2] == lists[1]);
    auto& ghost = *ghosted[1];
    auto& layer = std::get<BeginLayerCommand>(ghost.front());
    REQUIRE(layer.m_opacity == Scene::GHOST_OPACITY);
    REQUIRE(layer.m_mask);
    REQUIRE(std::holds_alternative<EndLayerCommand>(ghost.back()));
    auto& fill = std::get<FillCommand>(ghost[1]);
    REQUIRE(!fill.m_clip);
    auto renderer = CanvasRenderer();
    renderer.set_background(QColor(228, 228, 228));
    renderer.set_drawing(scene.get_drawing());
    auto offscreen = OffscreenRenderer(renderer);
    auto image = offscreen.render(QSize(200, 100), 1);
    auto inside = image.pixelColor(95, 20);
    REQUIRE(inside == QColor(255, 0, 0));
    auto outside = image.pixelColor(105, 20);
    REQUIRE(std::abs(outside.red() - 241) <= 1);
    REQUIRE(std::abs(outside.green() - 114) <= 1);
    REQUIRE(std::abs(outside.blue() - 114) <= 1);
    REQUIRE(image.pixelColor(150, 20) == QColor(228, 228, 228));
    auto drawn = ghosted[1];
    scene.set_ghosts({});
    scene.update();
    REQUIRE(scene.get_drawing()->get_lists() == lists);
    scene.set_ghosts({shape});
    scene.update();
    REQUIRE(scene.get_drawing()->get_lists()[1] == drawn);
  }

  TEST_CASE("floating") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    auto shape = transaction.append(board,
      make_header(make_translation(90, 10)),
      make_shape(Rect(0, 0, 20, 20), make_color(255, 0, 0)));
    transaction.append(board, make_header(make_translation(10, 10)),
      make_shape(Rect(0, 0, 20, 20), make_color(0, 255, 0)));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    scene.set_ghosts({shape});
    scene.set_floating({shape});
    scene.update();
    auto& floated = scene.get_drawing()->get_lists();
    REQUIRE(floated.size() == 2);
    auto& floating = *floated.back();
    auto& layer = std::get<BeginLayerCommand>(floating.front());
    REQUIRE(layer.m_opacity == Scene::FLOATING_OPACITY);
    REQUIRE(!layer.m_mask);
    REQUIRE(std::holds_alternative<EndLayerCommand>(floating.back()));
    auto renderer = CanvasRenderer();
    renderer.set_background(QColor(228, 228, 228));
    renderer.set_drawing(scene.get_drawing());
    auto offscreen = OffscreenRenderer(renderer);
    auto require_floating = [&] (int x) {
      auto image = offscreen.render(QSize(200, 100), 1);
      auto inside = image.pixelColor(x, 20);
      REQUIRE(inside.red() == 255);
      REQUIRE(std::abs(inside.green() - 26) <= 1);
      auto outside = image.pixelColor(x + 10, 20);
      REQUIRE(std::abs(outside.red() - 252) <= 1);
      REQUIRE(std::abs(outside.green() - 23) <= 1);
      REQUIRE(image.pixelColor(20, 20) == QColor(0, 255, 0));
    };
    require_floating(95);
    {
      auto moved = Transaction(document);
      auto header = document.get(shape).m_header;
      header.m_transform = make_translation(8, 0) * header.m_transform;
      moved.replace_header(header);
      moved.commit();
    }
    scene.update();
    renderer.set_drawing(scene.get_drawing());
    require_floating(99);
    {
      auto moved = Transaction(document);
      auto header = document.get(shape).m_header;
      header.m_transform = make_translation(-8, 0) * header.m_transform;
      moved.replace_header(header);
      moved.commit();
    }
    scene.set_floating({});
    scene.set_ghosts({});
    scene.update();
    auto fresh = Scene(document, TOLERANCE);
    fresh.update();
    REQUIRE(is_equal(flatten(scene), flatten(fresh)));
  }

  TEST_CASE("restored_text") {
    for(auto is_updated : {false, true}) {
      auto document = Document();
      auto transaction = Transaction(document);
      auto board = transaction.append(
        NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
      auto text = transaction.append(board,
        make_header(make_translation(10, 50)), make_text(u"Text"));
      transaction.commit();
      document.clear_history();
      auto device = make_scale(1.5, 1.5);
      auto region = Rect(0, 0, 200, 200);
      auto scene = Scene(document, TOLERANCE);
      scene.set_text_transform(device);
      scene.update(region, std::chrono::hours(1));
      REQUIRE(!scene.is_rasterized());
      {
        auto removal = Transaction(document);
        removal.remove(text);
        removal.commit();
      }
      if(is_updated) {
        scene.update(region, std::chrono::hours(1));
      }
      scene.rasterize(region, std::chrono::hours(1));
      REQUIRE(document.undo());
      do {
        scene.update(region, std::chrono::hours(1));
        scene.rasterize(region, std::chrono::hours(1));
      } while(!scene.is_current() || !scene.is_rasterized());
      auto fresh = Scene(document, TOLERANCE);
      fresh.set_text_transform(device);
      fresh.update();
      REQUIRE(is_equal(flatten(scene), flatten(fresh)));
    }
  }

  TEST_CASE("ghost_text") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    auto group = transaction.append(board, make_header(), Group());
    transaction.append(group, make_header(make_translation(80, 10)),
      make_text(u"Outside"));
    transaction.append(group, make_header(make_translation(10, 50)),
      make_text(u"Inside"));
    transaction.commit();
    auto device = make_translation(0.25, 0.5) * make_scale(1.5, 1.5);
    auto region = Rect(0, 0, 200, 200);
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(device);
    scene.set_ghosts({group});
    auto settle = [&] {
      do {
        scene.update(region, std::chrono::hours(1));
        scene.rasterize(region, std::chrono::hours(1));
      } while(!scene.is_current() || !scene.is_rasterized());
    };
    auto is_settled_equal = [&] {
      auto fresh = Scene(document, TOLERANCE);
      fresh.set_text_transform(device);
      fresh.set_ghosts({group});
      fresh.update();
      return is_equal(flatten(scene), flatten(fresh));
    };
    settle();
    REQUIRE(scene.get_drawing()->get_lists().size() == 2);
    REQUIRE(is_settled_equal());
    for(auto& offset : {Point(1.25, 0.5), Point(-3, 2)}) {
      displace(document, group, offset);
      scene.update(region, std::chrono::hours(1));
      REQUIRE(!scene.is_rasterized());
      settle();
      REQUIRE(is_settled_equal());
    }
  }

  TEST_CASE("ghost_text_region") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    auto group = transaction.append(board, make_header(), Group());
    transaction.append(group, make_header(make_translation(80, 10)),
      make_text(u"Outside"));
    auto far = transaction.append(NodeId(),
      make_header(make_translation(5000, 0)),
      make_shape(Rect(0, 0, 20, 20), make_color(0, 0, 255)));
    transaction.commit();
    auto device = make_scale(2, 2);
    auto region = Rect(0, 0, 200, 200);
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(device);
    scene.set_text_region(region);
    scene.set_ghosts({group});
    auto settle = [&] {
      do {
        scene.update(region, std::chrono::hours(1));
        scene.rasterize(region, std::chrono::hours(1));
      } while(!scene.is_current() || !scene.is_rasterized());
    };
    settle();
    {
      auto transaction = Transaction(document);
      for(auto& id : {group, far}) {
        auto header = document.get(id).m_header;
        header.m_transform = make_translation(2, 3) * header.m_transform;
        transaction.replace_header(header);
      }
      transaction.commit();
    }
    settle();
    auto fresh = Scene(document, TOLERANCE);
    fresh.set_text_transform(device);
    fresh.set_text_region(region);
    fresh.set_ghosts({group});
    fresh.update();
    REQUIRE(is_equal(flatten(scene), flatten(fresh)));
  }

  TEST_CASE("distant_ghost_text") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    auto group = transaction.append(board, make_header(), Group());
    transaction.append(group, make_header(make_translation(400, 10)),
      make_text(u"Outside"));
    transaction.commit();
    auto region = Rect(300, 0, 200, 200);
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(make_scale(2, 2));
    scene.set_text_region(Rect(1000, 0, 200, 200));
    scene.set_ghosts({group});
    auto settle = [&] {
      do {
        scene.update(region, std::chrono::hours(1));
        scene.rasterize(region, std::chrono::hours(1));
      } while(!scene.is_current() || !scene.is_rasterized());
    };
    auto is_rasterized = [&] (double scale) {
      settle();
      auto fresh = Scene(document, TOLERANCE);
      fresh.set_text_transform(make_scale(scale, scale));
      fresh.set_ghosts({group});
      fresh.update();
      REQUIRE(fresh.get_drawing()->get_lists().size() == 2);
      auto& lists = scene.get_drawing()->get_lists();
      REQUIRE(lists.size() == 2);
      return is_equal(*lists[0], *fresh.get_drawing()->get_lists()[0]);
    };
    REQUIRE(!is_rasterized(2));
    scene.set_text_region(region);
    REQUIRE(is_rasterized(2));
    scene.set_text_transform(make_scale(3, 3));
    REQUIRE(is_rasterized(3));
  }

  TEST_CASE("referenced_ghost_text") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto master = transaction.insert_root(make_header(), Group());
    transaction.append(master, make_header(), make_text(u"Text"));
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    auto compound = make_cell(4);
    compound.m_geometry = CompoundShape();
    auto shape = transaction.append(board, make_header(), compound);
    auto group = transaction.append(
      shape, make_header(make_translation(400, 10)), Group());
    transaction.append(group, make_header(), Reference(master));
    transaction.commit();
    auto region = Rect(300, 0, 200, 200);
    auto distant = Rect(1000, 0, 200, 200);
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(make_scale(2, 2));
    scene.set_text_region(distant);
    scene.set_ghosts({group});
    auto is_fresh = [&] (const Rect& region) {
      for(auto i = 0; i != 10; ++i) {
        if(!scene.is_current()) {
          scene.update(region, std::chrono::hours(1));
        } else if(!scene.is_rasterized()) {
          scene.rasterize(region, std::chrono::hours(1));
        }
      }
      REQUIRE(scene.is_current());
      REQUIRE(scene.is_rasterized());
      auto fresh = Scene(document, TOLERANCE);
      fresh.set_text_transform(scene.get_text_transform());
      fresh.set_text_region(scene.get_text_region());
      fresh.set_ghosts({group});
      fresh.update();
      REQUIRE(scene.get_drawing()->get_lists().size() == 2);
      return is_equal(flatten(scene), flatten(fresh));
    };
    REQUIRE(is_fresh(distant));
    scene.set_text_region(region);
    REQUIRE(is_fresh(region));
    displace(document, group, Point(10.25, 0));
    REQUIRE(is_fresh(region));
  }

  TEST_CASE("blank_ghost_text") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    auto text = transaction.append(
      board, make_header(make_translation(10, 50)), make_text(u" "));
    transaction.commit();
    auto region = Rect(1000, 0, 200, 200);
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(make_scale(2, 2));
    scene.set_text_region(region);
    scene.set_ghosts({text});
    for(auto i = 0; i != 10; ++i) {
      scene.update(region, std::chrono::hours(1));
      if(scene.is_current()) {
        scene.rasterize(region, std::chrono::hours(1));
      }
    }
    REQUIRE(scene.is_current());
    REQUIRE(scene.is_rasterized());
  }

  TEST_CASE("translated_ghosts") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    auto group = transaction.append(
      board, make_header(make_translation(10, 10)), Group());
    transaction.append(group, make_header(),
      make_shape(Rect(0, 0, 20, 20), make_color(255, 0, 0)));
    transaction.append(group, make_header(make_translation(5, 30)),
      make_text(u"Text"));
    transaction.commit();
    auto device = make_scale(1.5, 1.5);
    auto region = Rect(0, 0, 200, 200);
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(device);
    scene.set_ghosts({group});
    auto settle = [&] {
      do {
        scene.update(region, std::chrono::hours(1));
        scene.rasterize(region, std::chrono::hours(1));
      } while(!scene.is_current() || !scene.is_rasterized());
    };
    auto is_settled_equal = [&] {
      auto fresh = Scene(document, TOLERANCE);
      fresh.set_text_transform(device);
      fresh.set_ghosts({group});
      fresh.update();
      return is_equal(flatten(scene), flatten(fresh));
    };
    settle();
    REQUIRE(scene.get_drawing()->get_lists().size() == 1);
    for(auto& offset : {Point(20, 5), Point(60, 0), Point(-60, 0)}) {
      displace(document, group, offset);
      scene.update(region, std::chrono::hours(1));
      auto is_outside = document.get(group).m_header.m_transform.m_tx > 80;
      REQUIRE(scene.get_drawing()->get_lists().size() ==
        (is_outside ? 2 : 1));
      settle();
      REQUIRE(is_settled_equal());
    }
  }

  TEST_CASE("moved_ghosts") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    auto group = transaction.append(
      board, make_header(make_translation(80, 10)), Group());
    transaction.append(group, make_header(),
      make_shape(Rect(0, 0, 40, 20), make_color(255, 0, 0)));
    transaction.append(group, make_header(make_translation(5, 30)),
      make_text(u"Outside"));
    transaction.commit();
    auto device = make_scale(1.5, 1.5);
    auto region = Rect(0, 0, 200, 200);
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(device);
    scene.set_ghosts({group});
    scene.update();
    REQUIRE(scene.get_drawing()->get_lists().size() == 2);
    auto ghost = scene.get_drawing()->get_lists()[0];
    auto offset = Point(7, 3);
    displace(document, group, offset);
    scene.update(region, std::chrono::hours(1));
    auto moved = scene.get_drawing()->get_lists()[0];
    REQUIRE(moved != ghost);
    REQUIRE(moved->size() == ghost->size());
    for(auto i = std::size_t(1); i + 1 < ghost->size(); ++i) {
      auto& before = std::get<FillCommand>((*ghost)[i]);
      auto& after = std::get<FillCommand>((*moved)[i]);
      REQUIRE(after.m_path == before.m_path);
      REQUIRE(after.m_transform ==
        make_translation(offset.m_x, offset.m_y) * before.m_transform);
    }
    do {
      scene.update(region, std::chrono::hours(1));
      scene.rasterize(region, std::chrono::hours(1));
    } while(!scene.is_current() || !scene.is_rasterized());
    auto fresh = Scene(document, TOLERANCE);
    fresh.set_text_transform(device);
    fresh.set_ghosts({group});
    fresh.update();
    REQUIRE(is_equal(flatten(scene), flatten(fresh)));
  }

  TEST_CASE("ghosts_settled_with_text") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 200, 200)));
    auto group = transaction.append(
      board, make_header(make_translation(50, 50)), Group());
    transaction.append(group, make_header(),
      make_shape(Rect(0, 0, 40, 20), make_color(255, 0, 0)));
    transaction.append(group, make_header(make_translation(5, 30)),
      make_text(u"Text"));
    transaction.commit();
    auto device = make_scale(1.5, 1.5);
    auto region = Rect(0, 0, 300, 300);
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(device);
    scene.set_ghosts({group});
    scene.update();
    for(auto& offset : {Point(7.25, 3), Point(110, 0), Point(-15, 0),
        Point(0.5, 0), Point(-90, 0)}) {
      displace(document, group, offset);
      scene.update(region, std::chrono::hours(1));
      REQUIRE(scene.is_current());
      scene.rasterize(region, std::chrono::hours(1));
      REQUIRE(scene.is_current());
      REQUIRE(scene.is_rasterized());
      auto fresh = Scene(document, TOLERANCE);
      fresh.set_text_transform(device);
      fresh.set_ghosts({group});
      fresh.update();
      REQUIRE(is_equal(flatten(scene), flatten(fresh)));
    }
  }

  TEST_CASE("separately_moved_ghosts") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    auto outside = transaction.append(
      board, make_header(make_translation(80, 10)), Group());
    transaction.append(outside, make_header(),
      make_shape(Rect(0, 0, 40, 20), make_color(255, 0, 0)));
    auto inside = transaction.append(
      board, make_header(make_translation(20, 50)), make_text(u"Inside"));
    transaction.commit();
    auto region = Rect(0, 0, 200, 200);
    auto scene = Scene(document, TOLERANCE);
    scene.set_ghosts({outside, inside});
    scene.update();
    REQUIRE(scene.get_drawing()->get_lists().size() == 2);
    auto ghost = scene.get_drawing()->get_lists()[0];
    auto mask =
      std::get<BeginLayerCommand>(ghost->front()).m_mask->m_path;
    auto text = std::get<FillCommand>(
      scene.get_drawing()->get_lists()[1]->back()).m_path;
    auto moving = Transaction(document);
    for(auto& id : {outside, inside}) {
      auto header = document.get(id).m_header;
      header.m_transform = make_translation(7, 3) * header.m_transform;
      moving.replace_header(header);
    }
    moving.commit();
    scene.update(region, std::chrono::hours(1));
    auto& lists = scene.get_drawing()->get_lists();
    REQUIRE(lists.size() == 2);
    REQUIRE(lists[0] != ghost);
    REQUIRE(
      std::get<BeginLayerCommand>(lists[0]->front()).m_mask->m_path == mask);
    REQUIRE(std::get<FillCommand>(lists[1]->back()).m_path == text);
    do {
      scene.update(region, std::chrono::hours(1));
      scene.rasterize(region, std::chrono::hours(1));
    } while(!scene.is_current() || !scene.is_rasterized());
    auto fresh = Scene(document, TOLERANCE);
    fresh.set_ghosts({outside, inside});
    fresh.update();
    REQUIRE(is_equal(flatten(scene), flatten(fresh)));
  }

  TEST_CASE("revealed") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto board = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 200, 200)));
    auto group = Group();
    group.m_scroll_group =
      ScrollGroup(ScrollDirection::VERTICAL, Size(0, 50), Point(0, 0));
    auto scroll = transaction.append(
      board, make_header(make_translation(20, 20)), group);
    auto content = transaction.append(scroll, make_header(),
      make_shape(Rect(0, 0, 100, 250), make_color(0, 0, 255)));
    transaction.append(board, make_header(make_translation(20, 100)),
      make_shape(Rect(0, 0, 50, 30), make_color(0, 255, 0)));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto lists = scene.get_drawing()->get_lists();
    auto render = [&] {
      auto renderer = CanvasRenderer();
      renderer.set_background(QColor(228, 228, 228));
      renderer.set_drawing(scene.get_drawing());
      auto offscreen = OffscreenRenderer(renderer);
      return offscreen.render(QSize(200, 300), 1);
    };
    auto is_near = [] (const QColor& color, int red, int green, int blue) {
      return std::abs(color.red() - red) <= 1 &&
        std::abs(color.green() - green) <= 1 &&
        std::abs(color.blue() - blue) <= 1;
    };
    auto image = render();
    REQUIRE(image.pixelColor(30, 30) == QColor(0, 0, 255));
    REQUIRE(image.pixelColor(90, 150) == QColor(255, 255, 255));
    REQUIRE(image.pixelColor(30, 110) == QColor(0, 255, 0));
    scene.set_revealed(scroll);
    scene.set_ghosts({content});
    REQUIRE(scene.get_revealed() == scroll);
    REQUIRE(!scene.is_current());
    scene.update();
    auto& revealed = scene.get_drawing()->get_lists();
    REQUIRE(revealed.size() == lists.size() + 1);
    auto& layer = std::get<BeginLayerCommand>(revealed.back()->front());
    REQUIRE(layer.m_opacity == Scene::GHOST_OPACITY);
    REQUIRE(layer.m_mask);
    image = render();
    REQUIRE(image.pixelColor(30, 30) == QColor(0, 0, 255));
    REQUIRE(is_near(image.pixelColor(90, 150), 128, 128, 255));
    REQUIRE(is_near(image.pixelColor(30, 110), 0, 128, 128));
    REQUIRE(is_near(image.pixelColor(50, 230), 114, 114, 241));
    REQUIRE(image.pixelColor(150, 150) == QColor(255, 255, 255));
    scene.set_revealed(NodeId());
    scene.set_ghosts({});
    scene.update();
    REQUIRE(scene.get_drawing()->get_lists() == lists);
  }

  TEST_CASE("edit") {
    auto document = Document();
    auto transaction = std::optional<Transaction>(std::in_place, document);
    auto first = transaction->append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 100, 100)));
    transaction->append(first, make_header(make_translation(10, 10)),
      make_shape(Rect(0, 0, 20, 20), make_color(255, 0, 0)));
    auto second = transaction->append(
      NodeId(), make_header(), make_artboard(Rect(200, 0, 100, 100)));
    transaction->append(second, make_header(make_translation(10, 10)),
      make_shape(Rect(0, 0, 20, 20), make_color(0, 255, 0)));
    auto shape = transaction->append(second,
      make_header(make_translation(50, 50)),
      make_shape(Rect(0, 0, 10, 10), make_color(0, 0, 255)));
    transaction->commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto lists = scene.get_drawing()->get_lists();
    transaction.emplace(document);
    transaction->replace_payload(
      shape, make_shape(Rect(0, 0, 10, 10), make_color(255, 255, 0)));
    transaction->commit();
    REQUIRE(!scene.is_current());
    auto damage = scene.update();
    REQUIRE(scene.is_current());
    REQUIRE(is_rebuilt_equal(document, scene));
    auto& edited = scene.get_drawing()->get_lists();
    REQUIRE(edited[0] == lists[0]);
    REQUIRE(edited[1] != lists[1]);
    REQUIRE(is_touching(damage, Rect(250, 50, 10, 10)));
    REQUIRE(!is_touching(damage, Rect(0, 0, 100, 100)));
    REQUIRE(!is_touching(damage, Rect(210, 10, 20, 20)));
    document.undo();
    scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
  }

  TEST_CASE("reference_source") {
    auto document = Document();
    auto transaction = std::optional<Transaction>(std::in_place, document);
    auto master = transaction->insert_root(make_header(), Group());
    auto source = transaction->append(master,
      make_header(make_translation(1, 1)),
      make_shape(Rect(0, 0, 4, 4), make_color(255, 0, 0)));
    auto instance = transaction->append(
      NodeId(), make_header(make_translation(10, 10)), Group());
    transaction->append(instance, make_header(), Reference(source));
    transaction->append(NodeId(), make_header(make_translation(100, 100)),
      make_shape(Rect(0, 0, 4, 4), make_color(0, 255, 0)));
    transaction->commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto lists = scene.get_drawing()->get_lists();
    transaction.emplace(document);
    transaction->replace_payload(
      source, make_shape(Rect(0, 0, 8, 8), make_color(0, 0, 255)));
    transaction->commit();
    auto damage = scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    auto& edited = scene.get_drawing()->get_lists();
    REQUIRE(edited[0] != lists[0]);
    REQUIRE(edited[1] == lists[1]);
    REQUIRE(is_touching(damage, Rect(11, 11, 8, 8)));
    transaction.emplace(document);
    transaction->append(master, make_header(make_translation(2, 2)),
      make_shape(Rect(0, 0, 1, 1), make_color(0, 0, 0)));
    transaction->commit();
    scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
  }

  TEST_CASE("scroll_group") {
    auto document = Document();
    auto transaction = std::optional<Transaction>(std::in_place, document);
    auto group = Group();
    group.m_scroll_group =
      ScrollGroup(ScrollDirection::PANNING, Size(5, 5), Point(0, 0));
    auto master = transaction->insert_root(make_header(), Group());
    auto source = transaction->append(master, make_header(), group);
    transaction->append(source, make_header(),
      make_shape(Rect(0, 0, 20, 20), make_color(255, 0, 0)));
    auto instance = transaction->append(
      NodeId(), make_header(make_translation(10, 10)), Group());
    transaction->append(instance, make_header(), Reference(source));
    transaction->commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    REQUIRE(scene.get_drawing()->get_bounds() == Rect(10, 10, 5, 5));
    transaction.emplace(document);
    group.m_scroll_group->m_viewport = Size(8, 6);
    transaction->replace_payload(source, group);
    transaction->commit();
    auto damage = scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    REQUIRE(scene.get_drawing()->get_bounds() == Rect(10, 10, 8, 6));
    REQUIRE(is_touching(damage, Rect(16, 11, 1, 4)));
  }

  TEST_CASE("broken_reference") {
    auto document = Document();
    auto transaction = std::optional<Transaction>(std::in_place, document);
    auto master = transaction->insert_root(make_header(), Group());
    auto source = transaction->append(master, make_header(),
      make_shape(Rect(0, 0, 4, 4), make_color(255, 0, 0)));
    auto instance = transaction->append(NodeId(), make_header(), Group());
    transaction->append(instance, make_header(), Reference(source));
    transaction->commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    transaction.emplace(document);
    transaction->remove(source);
    transaction->commit();
    scene.update();
    REQUIRE(flatten(scene).empty());
    document.undo();
    scene.update();
    REQUIRE(flatten(scene).size() == 1);
    REQUIRE(is_rebuilt_equal(document, scene));
  }

  TEST_CASE("text") {
    auto document = Document();
    auto transaction = std::optional<Transaction>(std::in_place, document);
    auto text = transaction->append(NodeId(),
      make_header(make_translation(5, 30)), make_text(u"Text"));
    transaction->append(NodeId(), make_header(make_translation(100, 0)),
      make_shape(Rect(0, 0, 4, 4), make_color(255, 0, 0)));
    transaction->commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto lists = scene.get_drawing()->get_lists();
    transaction.emplace(document);
    transaction->replace_payload(text, make_text(u"Longer text"));
    transaction->commit();
    scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    auto& edited = scene.get_drawing()->get_lists();
    REQUIRE(edited[0] != lists[0]);
    REQUIRE(edited[1] == lists[1]);
  }

  TEST_CASE("edited_text") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto payload = make_text(u"Text");
    payload.m_is_flipped_vertically = true;
    auto flip = Matrix(-1, 0, 0, -1, 80, 30);
    auto text = transaction.append(NodeId(), make_header(flip), payload);
    transaction.append(NodeId(), make_header(make_translation(100, 0)),
      make_shape(Rect(0, 0, 4, 4), make_color(255, 0, 0)));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto lists = scene.get_drawing()->get_lists();
    REQUIRE(std::get<FillCommand>(flatten(scene).front()).m_transform !=
      flip);
    scene.set_edited_text(text);
    REQUIRE(!scene.is_current());
    scene.update();
    auto& edited = scene.get_drawing()->get_lists();
    REQUIRE(edited[0] != lists[0]);
    REQUIRE(edited[1] == lists[1]);
    REQUIRE(std::get<FillCommand>(flatten(scene).front()).m_transform ==
      flip);
    scene.set_edited_text(text);
    REQUIRE(scene.is_current());
    scene.set_edited_text(NodeId());
    scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
  }

  TEST_CASE("text_transform") {
    auto document = Document();
    auto transaction = Transaction(document);
    transaction.append(NodeId(), make_header(make_translation(5, 30)),
      make_text(u"Text"));
    transaction.append(NodeId(), make_header(make_translation(100, 0)),
      make_shape(Rect(0, 0, 4, 4), make_color(255, 0, 0)));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto lists = scene.get_drawing()->get_lists();
    auto device = make_scale(2, 2);
    scene.set_text_transform(device);
    REQUIRE(scene.get_text_transform() == device);
    REQUIRE(!scene.is_current());
    scene.update();
    REQUIRE(scene.is_current());
    auto& rasterized = scene.get_drawing()->get_lists();
    REQUIRE(rasterized[0] != lists[0]);
    REQUIRE(rasterized[1] == lists[1]);
    auto builder = SceneBuilder(document, TOLERANCE);
    builder.set_text_transform(device);
    REQUIRE(is_equal(flatten(scene), builder.build()));
    scene.set_text_transform(device);
    REQUIRE(scene.is_current());
    scene.set_text_region(Rect(90, 0, 20, 20));
    REQUIRE(scene.get_text_region() == Rect(90, 0, 20, 20));
    REQUIRE(!scene.is_current());
    scene.update();
    REQUIRE(scene.is_current());
    REQUIRE(is_rebuilt_equal(document, scene));
    scene.set_text_region(Rect(0, 0, 50, 50));
    scene.update();
    REQUIRE(is_equal(flatten(scene), builder.build()));
    scene.set_text_transform(std::nullopt);
    scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
  }

  TEST_CASE("rasterize") {
    auto document = Document();
    auto transaction = Transaction(document);
    transaction.append(NodeId(), make_header(make_translation(5, 30)),
      make_text(u"Text"));
    transaction.append(NodeId(), make_header(make_translation(100, 0)),
      make_shape(Rect(0, 0, 4, 4), make_color(255, 0, 0)));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    auto device = make_scale(2, 2);
    scene.set_text_transform(device);
    auto region = Rect(0, 0, 200, 200);
    scene.update(region, std::chrono::hours(1));
    REQUIRE(scene.is_current());
    REQUIRE(!scene.is_rasterized());
    REQUIRE(is_rebuilt_equal(document, scene));
    auto lists = scene.get_drawing()->get_lists();
    auto damage = scene.rasterize(region, std::chrono::hours(1));
    REQUIRE(scene.is_current());
    REQUIRE(scene.is_rasterized());
    REQUIRE(is_touching(damage, Rect(5, 20, 10, 10)));
    auto& rasterized = scene.get_drawing()->get_lists();
    REQUIRE(rasterized[0] != lists[0]);
    REQUIRE(rasterized[1] == lists[1]);
    auto builder = SceneBuilder(document, TOLERANCE);
    builder.set_text_transform(device);
    REQUIRE(is_equal(flatten(scene), builder.build()));
  }

  TEST_CASE("text_region") {
    auto document = Document();
    auto transaction = Transaction(document);
    transaction.append(NodeId(), make_header(make_translation(5, 30)),
      make_text(u"Text"));
    transaction.append(NodeId(), make_header(make_translation(500, 30)),
      make_text(u"Text"));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(Matrix());
    scene.set_text_region(Rect(0, 0, 100, 100));
    scene.update();
    REQUIRE(scene.is_current());
    auto& lists = scene.get_drawing()->get_lists();
    REQUIRE(lists.size() == 2);
    REQUIRE(lists[0]->size() > 1);
    REQUIRE(lists[1]->size() == 1);
  }

  TEST_CASE("text_region_inside_group") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group =
      transaction.append(NodeId(), make_header(Matrix()), Group());
    transaction.append(
      group, make_header(make_translation(5, 30)), make_text(u"Text"));
    transaction.append(
      group, make_header(make_translation(500, 30)), make_text(u"Text"));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    auto device = make_scale(2, 2);
    scene.set_text_transform(device);
    scene.set_text_region(Rect(0, 0, 100, 100));
    scene.update();
    auto builder = SceneBuilder(document, TOLERANCE);
    builder.set_text_transform(device);
    auto rasterized = builder.build();
    auto outlined = flatten(scene);
    REQUIRE(outlined.size() < rasterized.size());
    scene.set_text_region(Rect(0, 0, 50, 100));
    REQUIRE(scene.is_current());
    scene.set_text_region(Rect(0, 0, 1000, 100));
    REQUIRE(!scene.is_current());
    scene.update();
    REQUIRE(is_equal(flatten(scene), rasterized));
  }

  TEST_CASE("update_rasterized") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group =
      transaction.append(NodeId(), make_header(Matrix()), Group());
    transaction.append(
      group, make_header(make_translation(5, 30)), make_text(u"Text"));
    transaction.append(
      group, make_header(make_translation(60, 30)), make_text(u"More"));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    auto region = Rect(0, 0, 200, 200);
    scene.set_text_transform(make_scale(2, 2));
    scene.update();
    auto device = make_scale(3, 3);
    scene.set_text_transform(device);
    REQUIRE(!scene.is_current());
    scene.update_rasterized(region, std::chrono::hours(1));
    REQUIRE(scene.is_current());
    REQUIRE(scene.is_rasterized());
    auto builder = SceneBuilder(document, TOLERANCE);
    builder.set_text_transform(device);
    REQUIRE(is_equal(flatten(scene), builder.build()));
  }

  TEST_CASE("moved_rasters") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto group = transaction.append(
      NodeId(), make_header(make_translation(5, 30)), Group());
    transaction.append(group, make_header(Matrix()), make_text(u"Text"));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    auto region = Rect(0, 0, 200, 200);
    auto device = make_scale(2, 2);
    scene.set_text_transform(device);
    scene.update();
    auto settled = flatten(scene).size();
    displace(document, group, Point(3.25, 1.5));
    scene.update(region, std::chrono::hours(1));
    REQUIRE(scene.is_current());
    REQUIRE(!scene.is_rasterized());
    REQUIRE(flatten(scene).size() == settled);
    scene.rasterize(region, std::chrono::hours(1));
    REQUIRE(scene.is_current());
    REQUIRE(scene.is_rasterized());
    auto builder = SceneBuilder(document, TOLERANCE);
    builder.set_text_transform(device);
    REQUIRE(is_equal(flatten(scene), builder.build()));
  }

  TEST_CASE("unrasterized_text") {
    auto document = Document();
    auto transaction = Transaction(document);
    transaction.append(NodeId(), make_header(make_translation(5, 30)),
      make_text(u"Text"));
    auto scroll = Group();
    scroll.m_scroll_group =
      ScrollGroup(ScrollDirection::VERTICAL, Size(40, 5), Point(0, 0));
    auto group = transaction.append(
      NodeId(), make_header(make_translation(100, 30)), scroll);
    transaction.append(
      group, make_header(make_translation(0, 0.5)), make_text(u"Text"));
    transaction.commit();
    for(auto scale : {0.01, 0.3, 0.5}) {
      auto scene = Scene(document, TOLERANCE);
      auto region = Rect(0, 0, 20000, 20000);
      scene.set_text_transform(make_scale(scale, scale));
      scene.set_text_region(region);
      for(auto i = 0; i != 20 &&
          (!scene.is_current() || !scene.is_rasterized()); ++i) {
        scene.update(region, std::chrono::hours(1));
        scene.rasterize(region, std::chrono::hours(1));
      }
      REQUIRE(scene.is_current());
      REQUIRE(scene.is_rasterized());
    }
  }

  TEST_CASE("clipped_text") {
    auto document = Document();
    auto transaction = Transaction(document);
    for(auto i = 0; i != 40; ++i) {
      auto scroll = Group();
      scroll.m_scroll_group = ScrollGroup(
        ScrollDirection::HORIZONTAL, Size(0.05 * i, 20), Point(0, 0));
      auto group = transaction.append(
        NodeId(), make_header(make_translation(100 * i, 30)), scroll);
      transaction.append(
        group, make_header(make_translation(0.3, 10)), make_text(u"HHH"));
    }
    transaction.commit();
    auto get_shown = [&] (const std::optional<Rect>& region) {
      auto scene = Scene(document, TOLERANCE);
      scene.set_text_transform(Matrix(1.6, 0, 0, 1.6, 0.3, 0.1));
      scene.set_text_region(region);
      scene.update();
      REQUIRE(scene.is_current());
      auto shown = std::vector<Rect>();
      for(auto i = std::size_t(0); i != 40; ++i) {
        shown.push_back(scene.get_drawing()->get_region(i).m_bounds);
      }
      return shown;
    };
    REQUIRE(
      get_shown(Rect(-10000, -10000, 20000, 20000)) == get_shown(std::nullopt));
  }

  TEST_CASE("canvas") {
    auto document = Document();
    auto transaction = std::optional<Transaction>(std::in_place, document);
    auto first = transaction->append(NodeId(), make_header(),
      make_shape(Rect(0, 0, 4, 4), make_color(255, 0, 0)));
    auto second = transaction->append(NodeId(), make_header(),
      make_shape(Rect(10, 0, 4, 4), make_color(0, 255, 0)));
    auto group = transaction->append(NodeId(), make_header(), Group());
    transaction->commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    transaction.emplace(document);
    transaction->move(first, NodeId(), 2);
    transaction->commit();
    auto damage = scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    REQUIRE(is_touching(damage, Rect(0, 0, 4, 4)));
    transaction.emplace(document);
    transaction->move(second, group, 0);
    transaction->append(NodeId(), make_header(),
      make_shape(Rect(20, 0, 4, 4), make_color(0, 0, 255)));
    transaction->remove(first);
    transaction->commit();
    damage = scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    REQUIRE(is_touching(damage, Rect(0, 0, 4, 4)));
    REQUIRE(is_touching(damage, Rect(20, 0, 4, 4)));
  }

  TEST_CASE("tolerance") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto stroked = make_shape(Rect(0, 0, 10, 10), make_color(255, 0, 0));
    stroked.m_geometry = EllipseShape(Point(5, 5), 5, 5);
    stroked.m_style.m_stroke = Stroke(make_color(0, 0, 0), 2);
    transaction.append(NodeId(), make_header(), stroked);
    transaction.append(NodeId(), make_header(),
      make_shape(Rect(20, 0, 10, 10), make_color(0, 255, 0)));
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto lists = scene.get_drawing()->get_lists();
    scene.set_tolerance(TOLERANCE * 1.5);
    REQUIRE(scene.is_current());
    scene.set_tolerance(TOLERANCE * 3);
    scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    scene.set_tolerance(TOLERANCE * 3.5);
    scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    scene.set_tolerance(TOLERANCE / 8);
    REQUIRE(!scene.is_current());
    scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    auto& refined = scene.get_drawing()->get_lists();
    REQUIRE(refined[0] != lists[0]);
    REQUIRE(refined[1] == lists[1]);
  }

  TEST_CASE("budget") {
    auto document = Document();
    auto transaction = Transaction(document);
    for(auto i = 0; i != 3; ++i) {
      auto shape = make_shape(Rect(0, 0, 10, 10), make_color(255, 0, 0));
      shape.m_style.m_stroke = Stroke(make_color(0, 0, 0), 2);
      transaction.append(
        NodeId(), make_header(make_translation(100 * i, 0)), shape);
    }
    transaction.commit();
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto lists = scene.get_drawing()->get_lists();
    scene.set_tolerance(TOLERANCE / 8);
    scene.update(Rect(195, 0, 20, 20), std::chrono::nanoseconds(0));
    REQUIRE(!scene.is_current());
    auto& partial = scene.get_drawing()->get_lists();
    REQUIRE(partial[0] == lists[0]);
    REQUIRE(partial[1] == lists[1]);
    REQUIRE(partial[2] != lists[2]);
    scene.update();
    REQUIRE(scene.is_current());
    REQUIRE(is_rebuilt_equal(document, scene));
  }

  TEST_CASE("retained_edits") {
    auto document = Document();
    auto sample = make_sample(document);
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto rebuilder = Rebuilder(document, scene);
    REQUIRE(rebuilder.is_rebuilt_equal());
    REQUIRE(scene.get_drawing()->get_lists().size() > 4);
    auto check = [&] {
      scene.update();
      REQUIRE(scene.is_current());
      REQUIRE(rebuilder.is_rebuilt_equal());
    };
    auto revisit = [&] {
      scene.update();
      REQUIRE(scene.is_current());
      REQUIRE(rebuilder.is_restored_equal());
    };
    displace(document, get_child(document, sample.m_grid, 300), Point(3, 2));
    check();
    recolor(document, get_child(document, sample.m_masked, 10),
      make_color(0, 255, 0));
    check();
    {
      auto masked = *document.get(sample.m_masked).get_group();
      masked.m_mask->m_shapes[0].m_geometry =
        EllipseShape(Point(100, 100), 90, 60);
      auto transaction = Transaction(document);
      transaction.replace_payload(sample.m_masked, masked);
      transaction.commit();
    }
    check();
    displace(document, get_child(document, sample.m_masked, 400), Point(-2, 1));
    check();
    {
      auto header = document.get(sample.m_faded).m_header;
      header.m_opacity = 0.75;
      auto transaction = Transaction(document);
      transaction.replace_header(header);
      transaction.commit();
    }
    check();
    displace(document, get_child(document, sample.m_faded, 5), Point(1, 1));
    check();
    {
      auto scroll = *document.get(sample.m_scroll).get_group();
      scroll.m_scroll_group->m_offset = Point(0, 80);
      auto transaction = Transaction(document);
      transaction.replace_payload(sample.m_scroll, scroll);
      transaction.commit();
    }
    check();
    displace(document, get_child(document, sample.m_scroll, 200), Point(0, 4));
    check();
    {
      auto header = document.get(sample.m_rotated).m_header;
      header.m_transform = header.m_transform * make_rotation(0.1);
      auto transaction = Transaction(document);
      transaction.replace_header(header);
      transaction.commit();
    }
    check();
    recolor(document, get_child(document, sample.m_rotated, 7),
      make_color(10, 20, 30));
    check();
    {
      auto header = document.get(sample.m_tilted).m_header;
      header.m_transform_3d->m_matrix[3] = 30;
      auto transaction = Transaction(document);
      transaction.replace_header(header);
      transaction.commit();
    }
    check();
    displace(document, get_child(document, sample.m_tilted, 99), Point(5, 5));
    check();
    {
      auto& children = document.get(sample.m_isolated).m_children;
      auto header = document.get(children.back()).m_header;
      header.m_blend_mode = BlendMode::NORMAL;
      auto transaction = Transaction(document);
      transaction.replace_header(header);
      transaction.commit();
    }
    check();
    recolor(document, get_child(document, sample.m_icon, 0),
      make_color(0, 0, 0));
    check();
    displace(document, get_child(document, sample.m_instances, 260),
      Point(2, 2));
    check();
    displace(document, get_child(document, sample.m_overridden, 3),
      Point(2, 2));
    check();
    {
      auto text = *document.get(sample.m_text).get_text();
      text.m_content = Shared(std::u16string(u"Longer text"));
      auto transaction = Transaction(document);
      transaction.replace_payload(sample.m_text, text);
      transaction.commit();
    }
    check();
    {
      auto& cell = get_child(document, sample.m_grid, 120);
      auto shape = *document.get(cell).get_shape();
      shape.m_style.m_effects.push_back(Blur(2, 0, 1, false, true));
      auto transaction = Transaction(document);
      transaction.replace_payload(cell, shape);
      transaction.commit();
    }
    check();
    {
      auto transaction = Transaction(document);
      transaction.insert(sample.m_grid, 10, make_header(), make_cell(3));
      transaction.remove(get_child(document, sample.m_grid, 400));
      transaction.move(
        get_child(document, sample.m_grid, 20), sample.m_faded, 0);
      transaction.move(get_child(document, sample.m_grid, 30), sample.m_grid,
        200);
      transaction.commit();
    }
    check();
    {
      auto header = document.get(sample.m_grid).m_header;
      header.m_is_visible = false;
      auto transaction = Transaction(document);
      transaction.replace_header(header);
      transaction.commit();
    }
    check();
    document.undo();
    check();
    displace(document, sample.m_content, Point(7, 0));
    check();
    scene.set_tolerance(TOLERANCE / 8);
    check();
    scene.set_tolerance(TOLERANCE);
    check();
    while(document.undo()) {
      revisit();
    }
    while(document.redo()) {
      revisit();
    }
  }

  TEST_CASE("translation") {
    auto document = Document();
    auto sample = make_sample(document);
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto rebuilder = Rebuilder(document, scene);
    auto check = [&] {
      scene.update();
      REQUIRE(scene.is_current());
      REQUIRE(rebuilder.is_rebuilt_equal());
    };
    auto revisit = [&] {
      scene.update();
      REQUIRE(scene.is_current());
      REQUIRE(rebuilder.is_restored_equal());
    };
    displace(document, sample.m_grid, Point(3, 2));
    check();
    displace(document, sample.m_grid, Point(-1, 4));
    check();
    displace(document, sample.m_masked, Point(5, -3));
    check();
    displace(document, sample.m_scroll, Point(0, -540));
    check();
    displace(document, sample.m_scroll, Point(0, 540));
    check();
    displace(document, sample.m_rotated, Point(2, 2));
    check();
    displace(document, sample.m_instances, Point(4, 1));
    check();
    displace(document, sample.m_overridden, Point(1, 1));
    check();
    displace(document, sample.m_faded, Point(1, 0.5));
    check();
    displace(document, sample.m_isolated, Point(0.25, 3));
    check();
    displace(document, sample.m_content, Point(7, 0));
    check();
    recolor(document, get_child(document, sample.m_grid, 30),
      make_color(1, 2, 3));
    check();
    displace(document, sample.m_grid, Point(1, 1));
    recolor(document, get_child(document, sample.m_grid, 31),
      make_color(4, 5, 6));
    check();
    displace(document, get_child(document, sample.m_grid, 32), Point(1, 1));
    displace(document, sample.m_grid, Point(1, 1));
    check();
    recolor(document, get_child(document, sample.m_icon, 0),
      make_color(9, 9, 9));
    displace(document, sample.m_instances, Point(1, 1));
    check();
    while(document.undo()) {
      revisit();
    }
    while(document.redo()) {
      revisit();
    }
  }

  TEST_CASE("retained_outlined_text") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto artboard = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 2000, 2000)));
    auto content = transaction.append(artboard, make_header(), Group());
    auto near = transaction.append(
      content, make_header(make_translation(10, 10)), Group());
    add_cells(transaction, near, CELL_COUNT);
    auto far = transaction.append(
      content, make_header(make_translation(1200, 10)), Group());
    add_cells(transaction, far, CELL_COUNT);
    transaction.append(
      far, make_header(make_translation(5, 30)), make_text(u"Text"));
    transaction.commit();
    auto device = make_scale(2, 2);
    auto region = Rect(0, 0, 600, 600);
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(device);
    scene.set_text_region(region);
    scene.update();
    displace(document, far, Point(-1100, 0));
    scene.update();
    REQUIRE(scene.is_current());
    auto fresh = Scene(document, TOLERANCE);
    fresh.set_text_transform(device);
    fresh.set_text_region(region);
    fresh.update();
    REQUIRE(is_equal(flatten(scene), flatten(fresh)));
  }

  TEST_CASE("retained_referenced_text") {
    auto document = Document();
    auto transaction = Transaction(document);
    auto master = transaction.insert_root(make_header(), Group());
    transaction.append(
      master, make_header(make_translation(0, 0)), make_text(u"Text"));
    auto artboard = transaction.append(
      NodeId(), make_header(), make_artboard(Rect(0, 0, 2000, 2000)));
    auto content = transaction.append(artboard, make_header(), Group());
    auto near = transaction.append(
      content, make_header(make_translation(10, 10)), Group());
    add_cells(transaction, near, CELL_COUNT);
    auto far = transaction.append(
      content, make_header(make_translation(1200, 10)), Group());
    add_cells(transaction, far, CELL_COUNT);
    transaction.append(
      far, make_header(make_translation(5, 30)), Reference(master));
    transaction.commit();
    auto device = make_scale(2, 2);
    auto region = Rect(0, 0, 600, 600);
    auto scene = Scene(document, TOLERANCE);
    scene.set_text_transform(device);
    scene.set_text_region(region);
    scene.update();
    displace(document, far, Point(-1100, 0));
    scene.update();
    REQUIRE(scene.is_current());
    auto fresh = Scene(document, TOLERANCE);
    fresh.set_text_transform(device);
    fresh.set_text_region(region);
    fresh.update();
    REQUIRE(is_equal(flatten(scene), flatten(fresh)));
  }

  TEST_CASE("retained_images") {
    auto document = Document();
    auto sample = make_sample(document);
    auto image = generate_node_id();
    {
      auto shape = make_cell(4);
      auto fill = ImageFill();
      fill.m_image = image;
      fill.m_size = Size(4, 2);
      shape.m_style.m_fill = fill;
      auto transaction = Transaction(document);
      transaction.insert(sample.m_grid, 100, make_header(), shape);
      transaction.commit();
    }
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    REQUIRE(!has_image(scene));
    auto lists = get_lists(scene);
    {
      auto transaction = Transaction(document);
      transaction.add_image(make_resource(image));
      transaction.commit();
    }
    scene.update();
    REQUIRE(has_image(scene));
    REQUIRE(is_rebuilt_equal(document, scene));
    REQUIRE(count_new(scene, lists) == 1);
    document.undo();
    scene.update();
    REQUIRE(!has_image(scene));
    REQUIRE(is_rebuilt_equal(document, scene));
  }

  TEST_CASE("splice") {
    auto document = Document();
    auto sample = make_sample(document);
    auto scene = Scene(document, TOLERANCE);
    scene.update();
    auto lists = get_lists(scene);
    auto& cell = get_child(document, sample.m_grid, 300);
    recolor(document, cell, make_color(1, 2, 3));
    auto damage = scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    REQUIRE(scene.get_drawing()->get_lists().size() == lists.size());
    REQUIRE(count_new(scene, lists) == 1);
    auto bounds = get_cell(300);
    REQUIRE(is_touching(damage, Rect(bounds.m_x + 10, bounds.m_y + 10,
      bounds.m_width, bounds.m_height)));
    REQUIRE(!is_touching(damage, Rect(10, 10, 100, 100)));
    REQUIRE(!is_touching(damage, Rect(500, 10, 260, 200)));
    lists = get_lists(scene);
    recolor(document, get_child(document, sample.m_faded, 300),
      make_color(1, 2, 3));
    damage = scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    REQUIRE(count_new(scene, lists) == 1);
    REQUIRE(!is_touching(damage, Rect(10, 10, 260, 200)));
    lists = get_lists(scene);
    displace(document, get_child(document, sample.m_small, 0), Point(5, 0));
    damage = scene.update();
    REQUIRE(count_new(scene, lists) == 1);
    REQUIRE(is_touching(damage, Rect(2115, 10, 8, 8)));
    REQUIRE(!is_touching(damage, Rect(0, 0, 2000, 2000)));
    lists = get_lists(scene);
    recolor(document, get_child(document, sample.m_icon, 0),
      make_color(9, 9, 9));
    damage = scene.update();
    REQUIRE(is_rebuilt_equal(document, scene));
    REQUIRE(!is_touching(damage, Rect(10, 10, 260, 200)));
    REQUIRE(is_touching(damage, Rect(501, 1001, 4, 4)));
  }
}
