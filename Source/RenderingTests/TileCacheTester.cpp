#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <numbers>
#include <utility>
#include <vector>
#include <doctest/doctest.h>
#include "Rellu/Geometry/Shapes.hpp"
#include "Rellu/Geometry/Stroke.hpp"
#include "Rellu/Rendering/CanvasRenderer.hpp"
#include "Rellu/Rendering/OffscreenRenderer.hpp"

using namespace Rellu;

namespace {
  const auto SIZE = QSize(200, 160);

  auto share(Path path) {
    return std::make_shared<const Path>(std::move(path));
  }

  DrawCommand make_fill(Path path, Color color) {
    return FillCommand(share(std::move(path)), Matrix(), SolidPaint(color));
  }

  std::shared_ptr<const DrawList> make_background() {
    auto list = std::make_shared<DrawList>();
    list->push_back(FillCommand(share(make_rectangle(Rect(0, 0, 200, 150))),
      Matrix(), GradientPaint(LinearGradient(Point(0, 0), Point(200, 150)),
        {GradientStop(0, make_color(255, 255, 255)),
          GradientStop(1, make_color(40, 120, 200))}, Matrix())));
    auto shadow = BeginLayerCommand();
    shadow.m_drop_shadows.push_back(
      Shadow(Point(5, 7), 4, make_color(0, 0, 0, 0.4)));
    list->push_back(shadow);
    list->push_back(make_fill(make_rectangle(Rect(30, 30, 40, 30),
      CornerRadii(6, 6, 6, 6)), make_color(250, 200, 0)));
    list->push_back(EndLayerCommand());
    auto blur = BeginLayerCommand();
    blur.m_blur = 3;
    list->push_back(blur);
    list->push_back(
      make_fill(make_ellipse(Point(115, 55), 15, 15), make_color(200, 0, 0)));
    list->push_back(EndLayerCommand());
    auto inner = BeginLayerCommand();
    inner.m_inner_shadows.push_back(
      Shadow(Point(2, 2), 3, make_color(0, 0, 0, 0.8)));
    list->push_back(inner);
    list->push_back(make_fill(
      make_rectangle(Rect(40, 90, 50, 30)), make_color(0, 160, 80)));
    list->push_back(EndLayerCommand());
    return list;
  }

  std::shared_ptr<const DrawList> make_foreground(Point offset) {
    auto list = std::make_shared<DrawList>();
    auto multiply = BeginLayerCommand();
    multiply.m_opacity = 0.8;
    multiply.m_blend_mode = BlendMode::MULTIPLY;
    list->push_back(multiply);
    list->push_back(make_fill(make_rectangle(Rect(60 + offset.m_x,
      50 + offset.m_y, 60, 40)), make_color(255, 100, 255)));
    list->push_back(EndLayerCommand());
    list->push_back(BackdropBlurCommand(
      share(make_rectangle(Rect(120, 80, 50, 40))), Matrix(), 5, 0.1,
      std::nullopt));
    list->push_back(make_fill(make_rectangle(Rect(120, 80, 50, 40)),
      make_color(255, 255, 255, 0.3)));
    auto masked = BeginLayerCommand();
    masked.m_mask = LayerMask(share(make_circle(Point(160, 30), 15)),
      Matrix());
    list->push_back(masked);
    list->push_back(make_fill(make_rectangle(Rect(140, 10, 50, 50)),
      make_color(0, 0, 200)));
    list->push_back(EndLayerCommand());
    auto image = QImage(8, 8, QImage::Format_RGBA8888_Premultiplied);
    for(auto y = 0; y != 8; ++y) {
      for(auto x = 0; x != 8; ++x) {
        image.setPixelColor(x, y, QColor(32 * x, 32 * y, 128, 255));
      }
    }
    list->push_back(FillCommand(share(make_rectangle(Rect(10, 110, 30, 30))),
      Matrix(), ImagePaint(std::make_shared<const ImageSource>(image),
        make_translation(10, 110) * make_scale(3.75, 3.75))));
    return list;
  }

  struct Harness {
    CanvasRenderer m_renderer;
    OffscreenRenderer m_offscreen;

    Harness(std::shared_ptr<const Drawing> drawing, int tile_size,
        const Matrix& view)
        : m_offscreen(m_renderer) {
      m_renderer.set_drawing(std::move(drawing));
      m_renderer.get_tiles().set_tile_size(tile_size);
      m_renderer.set_view(view);
    }

    QImage render() {
      auto image = m_offscreen.render(SIZE, 1);
      for(auto i = 0; i != 1000 && !m_renderer.is_complete(); ++i) {
        image = m_offscreen.render(SIZE, 1);
      }
      return image;
    }
  };

  std::shared_ptr<Drawing> make_drawing() {
    auto drawing = std::make_shared<Drawing>();
    drawing->set_lists({make_background(), make_foreground(Point(0, 0))});
    return drawing;
  }
}

TEST_SUITE("TileCache") {
  TEST_CASE("tiling") {
    auto drawing = make_drawing();
    for(auto& view : {make_translation(3.4, 7.6) * make_scale(1.5, 1.5),
        make_translation(-20, -10) * make_scale(2, 2),
        make_translation(-91.3, -45.8) * make_scale(3.3, 3.3),
        make_translation(17.5, 9.25) * make_scale(0.75, 0.75)}) {
      auto tiled = Harness(drawing, 16, view);
      auto single = Harness(drawing, 32, view);
      single.m_renderer.get_tiles().set_batch_size(1);
      auto whole = Harness(drawing, 4096, view);
      auto image = whole.render();
      REQUIRE(whole.m_renderer.is_complete());
      REQUIRE(tiled.render() == image);
      REQUIRE(single.render() == image);
    }
  }

  TEST_CASE("large_effects") {
    auto list = std::make_shared<DrawList>();
    auto shadow = BeginLayerCommand();
    shadow.m_drop_shadows.push_back(
      Shadow(Point(9, 13), 24, make_color(0, 0, 80, 0.7)));
    shadow.m_drop_shadows.push_back(
      Shadow(Point(-6, 4), 7, make_color(120, 0, 0, 0.5)));
    list->push_back(shadow);
    list->push_back(make_fill(make_rectangle(Rect(40, 30, 90, 70),
      CornerRadii(8, 8, 8, 8)), make_color(250, 250, 250)));
    auto inner = BeginLayerCommand();
    inner.m_blur = 11;
    list->push_back(inner);
    list->push_back(
      make_fill(make_ellipse(Point(85, 65), 25, 18), make_color(0, 140, 0)));
    list->push_back(EndLayerCommand());
    list->push_back(EndLayerCommand());
    auto drawing = std::make_shared<Drawing>();
    drawing->set_lists({make_background(), list});
    for(auto& view : {make_scale(1, 1),
        make_translation(3.4, 7.6) * make_scale(1.5, 1.5),
        make_translation(-61.3, -45.8) * make_scale(2.7, 2.7)}) {
      auto whole = Harness(drawing, 4096, view).render();
      for(auto size : {16, 40, 64}) {
        CAPTURE(size);
        REQUIRE(Harness(drawing, size, view).render() == whole);
      }
    }
  }

  TEST_CASE("batched_layers") {
    auto list = std::make_shared<DrawList>();
    for(auto i = 0; i != 6; ++i) {
      auto layer = BeginLayerCommand();
      layer.m_drop_shadows.push_back(
        Shadow(Point(1 + i, 3), 2 + i, make_color(0, 0, 0, 0.6)));
      list->push_back(layer);
      list->push_back(make_fill(make_rectangle(Rect(10 + 30 * i, 10, 20, 20)),
        make_color(40 * i, 200, 100)));
      list->push_back(EndLayerCommand());
    }
    for(auto mode : {BlendMode::NORMAL, BlendMode::MULTIPLY}) {
      auto group = BeginLayerCommand();
      group.m_opacity = 0.5;
      group.m_blend_mode = mode;
      list->push_back(group);
      auto y = mode == BlendMode::NORMAL ? 70.0 : 110.0;
      list->push_back(make_fill(
        make_ellipse(Point(20, y), 12, 12), make_color(255, 0, 0)));
      list->push_back(make_fill(
        make_rectangle(Rect(150, y - 10, 30, 20)), make_color(0, 0, 255)));
      list->push_back(EndLayerCommand());
    }
    auto drawing = std::make_shared<Drawing>();
    drawing->set_lists({make_background(), list});
    for(auto& view : {make_scale(1, 1),
        make_translation(3.4, 7.6) * make_scale(1.5, 1.5)}) {
      auto whole = Harness(drawing, 4096, view).render();
      REQUIRE(Harness(drawing, 40, view).render() == whole);
    }
  }

  TEST_CASE("pan") {
    auto drawing = make_drawing();
    auto view = make_translation(4, 3);
    auto tiled = Harness(drawing, 16, view);
    auto whole = Harness(drawing, 4096, view);
    REQUIRE(tiled.render() == whole.render());
    for(auto i = 0; i != 4; ++i) {
      tiled.m_offscreen.render(SIZE, 1);
    }
    auto panned = make_translation(15, -3);
    tiled.m_renderer.set_view(panned);
    whole.m_renderer.set_view(panned);
    tiled.m_renderer.get_tiles().set_budget(std::chrono::nanoseconds(0));
    auto image = tiled.m_offscreen.render(SIZE, 1);
    REQUIRE(image == whole.render());
    REQUIRE(tiled.render() == whole.render());
  }

  TEST_CASE("invalidation") {
    auto drawing = make_drawing();
    auto view = make_translation(2, 1) * make_scale(1.25, 1.25);
    auto tiled = Harness(drawing, 16, view);
    auto whole = Harness(drawing, 4096, view);
    REQUIRE(tiled.render() == whole.render());
    auto damage = drawing->set_lists(
      {drawing->get_lists()[0], make_foreground(Point(-20, 30))});
    REQUIRE(!damage.empty());
    tiled.m_renderer.invalidate(damage);
    whole.m_renderer.invalidate(damage);
    auto image = tiled.render();
    REQUIRE(image == whole.render());
    REQUIRE(image == Harness(drawing, 4096, view).render());
  }

  TEST_CASE("partial_damage") {
    auto make_list = [] (Point offset) {
      auto list = std::make_shared<DrawList>();
      list->push_back(make_fill(make_ellipse(Point(50, 40) + offset, 6, 6),
        make_color(20, 20, 200)));
      return list;
    };
    for(auto& view : {make_scale(1, 1),
        make_translation(3.4, 7.6) * make_scale(1.5, 1.5)}) {
      auto drawing = std::make_shared<Drawing>();
      drawing->set_lists({make_background(), make_list(Point(0, 0)),
        make_foreground(Point(0, 0))});
      auto tiled = Harness(drawing, 64, view);
      REQUIRE(tiled.render() == Harness(drawing, 4096, view).render());
      for(auto i = 1; i != 6; ++i) {
        tiled.m_renderer.invalidate(drawing->set_lists(
          {drawing->get_lists()[0], make_list(Point(13 * i, 9 * i)),
            drawing->get_lists()[2]}));
        REQUIRE(tiled.render() == Harness(drawing, 4096, view).render());
      }
    }
  }

  TEST_CASE("subpath_damage") {
    auto make_list = [] (double width) {
      auto path = Path();
      for(auto& rect : {Rect(20, 20, 50, 12), Rect(20, 60, width, 12),
          Rect(20, 100, 50, 12)}) {
        path.move_to(rect.get_top_left());
        path.line_to(Point(rect.get_right(), rect.get_top()));
        path.line_to(rect.get_bottom_right());
        path.line_to(Point(rect.get_left(), rect.get_bottom()));
        path.close();
      }
      auto layer = BeginLayerCommand();
      layer.m_opacity = 0.8;
      layer.m_drop_shadows.push_back(
        Shadow(Point(6, 9), 3, make_color(0, 0, 0, 0.6)));
      layer.m_inner_shadows.push_back(
        Shadow(Point(2, 3), 2, make_color(0, 0, 80, 0.7)));
      auto list = std::make_shared<DrawList>();
      list->push_back(layer);
      list->push_back(
        make_fill(make_rectangle(Rect(100, 20, 30, 30)), make_color(0, 90, 0)));
      list->push_back(FillCommand(
        share(std::move(path)), Matrix(), SolidPaint(make_color(20, 20, 20))));
      list->push_back(EndLayerCommand());
      return list;
    };
    auto view = make_translation(3.4, 7.6) * make_scale(1.5, 1.5);
    auto drawing = std::make_shared<Drawing>();
    drawing->set_lists({make_background(), make_list(50)});
    auto tiled = Harness(drawing, 16, view);
    REQUIRE(tiled.render() == Harness(drawing, 4096, view).render());
    for(auto width : {70.0, 20.0, 50.0}) {
      tiled.m_renderer.invalidate(drawing->set_lists(
        {drawing->get_lists()[0], make_list(width)}));
      REQUIRE(tiled.render() == Harness(drawing, 4096, view).render());
    }
  }

  TEST_CASE("antialiasing_damage") {
    auto make_list = [] (int count) {
      auto path = Path();
      path.move_to(Point(20.3, 20.2));
      path.line_to(Point(60.7, 26.4));
      path.line_to(Point(24.6, 38.9));
      path.close();
      path.move_to(Point(20, 60));
      for(auto i = 1; i <= count; ++i) {
        path.line_to(Point(20 + 100.0 * i / count, 60 + 10 * (i % 2)));
      }
      path.line_to(Point(70, 110));
      path.close();
      auto list = std::make_shared<DrawList>();
      list->push_back(FillCommand(
        share(std::move(path)), Matrix(), SolidPaint(make_color(20, 20, 20))));
      return list;
    };
    for(auto scale : {1.0, 1.5}) {
      auto view = make_scale(scale, scale);
      auto drawing = std::make_shared<Drawing>();
      drawing->set_lists({make_background(), make_list(2)});
      auto tiled = Harness(drawing, 16, view);
      tiled.render();
      for(auto count : {200, 2}) {
        tiled.m_renderer.invalidate(drawing->set_lists(
          {drawing->get_lists()[0], make_list(count)}));
        REQUIRE(tiled.render() == Harness(drawing, 4096, view).render());
      }
    }
  }

  TEST_CASE("mask_damage") {
    auto make_list = [] (double width) {
      auto path = Path();
      path.move_to(Point(22.728068899576481, 23.827666733730357));
      path.line_to(Point(31.73867475457045, 25.467018894078578));
      path.line_to(Point(23.696153206689253, 23.166450089416919));
      path.close();
      path.move_to(Point(20, 40));
      for(auto i = 1; i <= 40; ++i) {
        path.line_to(Point(20 + width * i / 40, 40 + 0.5 * (i % 2)));
      }
      path.line_to(Point(20, 45));
      path.close();
      auto list = std::make_shared<DrawList>();
      list->push_back(FillCommand(
        share(std::move(path)), Matrix(), SolidPaint(make_color(20, 20, 20))));
      return list;
    };
    auto drawing = std::make_shared<Drawing>();
    drawing->set_lists({make_background(), make_list(8)});
    auto tiled = Harness(drawing, 16, Matrix());
    tiled.render();
    for(auto width : {150.0, 8.0}) {
      tiled.m_renderer.invalidate(drawing->set_lists(
        {drawing->get_lists()[0], make_list(width)}));
      REQUIRE(tiled.render() == Harness(drawing, 4096, Matrix()).render());
    }
  }

  TEST_CASE("contour_damage") {
    auto make_list = [] (double top, FillRule rule, bool has_hole) {
      auto path = Path(rule);
      auto add = [&] (const Rect& rect, bool is_reversed) {
        auto corners = std::vector<Point>({rect.get_top_left(),
          Point(rect.get_right(), rect.get_top()), rect.get_bottom_right(),
          Point(rect.get_left(), rect.get_bottom())});
        if(is_reversed) {
          std::reverse(corners.begin(), corners.end());
        }
        path.move_to(corners[0]);
        for(auto i = std::size_t(1); i != corners.size(); ++i) {
          path.line_to(corners[i]);
        }
        path.close();
      };
      add(Rect(8.5, top, 180, 6), false);
      if(has_hole) {
        add(Rect(120.25, top + 1.5, 14, 3), true);
      }
      auto list = std::make_shared<DrawList>();
      list->push_back(FillCommand(
        share(std::move(path)), Matrix(), SolidPaint(make_color(20, 20, 20))));
      return list;
    };
    for(auto rule : {FillRule::NON_ZERO, FillRule::EVEN_ODD}) {
      for(auto top : {40.0, 40.3, 41.6, 42.85, 43.1}) {
        CAPTURE(top);
        auto drawing = std::make_shared<Drawing>();
        drawing->set_lists({make_background(), make_list(top, rule, true)});
        auto tiled = Harness(drawing, 16, Matrix());
        tiled.render();
        tiled.m_renderer.invalidate(drawing->set_lists(
          {drawing->get_lists()[0], make_list(top, rule, false)}));
        REQUIRE(tiled.render() == Harness(drawing, 4096, Matrix()).render());
        tiled.m_renderer.invalidate(drawing->set_lists(
          {drawing->get_lists()[0], make_list(top, rule, true)}));
        REQUIRE(tiled.render() == Harness(drawing, 4096, Matrix()).render());
      }
    }
  }

  TEST_CASE("shared_images") {
    auto drawing = make_drawing();
    auto view = make_translation(2, 1) * make_scale(1.25, 1.25);
    auto tiled = Harness(drawing, 16, view);
    tiled.m_renderer.get_tiles().set_batch_size(1);
    REQUIRE(tiled.render() == Harness(drawing, 4096, view).render());
    for(auto& offset : {Point(-20, 30), Point(40, -10), Point(0, 0)}) {
      tiled.m_renderer.invalidate(drawing->set_lists(
        {drawing->get_lists()[0], make_foreground(offset)}));
      REQUIRE(tiled.render() == Harness(drawing, 4096, view).render());
    }
  }

  TEST_CASE("zoom") {
    auto drawing = make_drawing();
    auto tiled = Harness(drawing, 16, make_scale(1, 1));
    tiled.render();
    auto view = make_translation(-30, -20) * make_scale(2, 2);
    tiled.m_renderer.set_view(view);
    tiled.m_renderer.get_tiles().set_budget(std::chrono::nanoseconds(0));
    tiled.m_renderer.get_tiles().set_batch_size(1);
    tiled.m_offscreen.render(SIZE, 1);
    REQUIRE(!tiled.m_renderer.is_complete());
    REQUIRE(tiled.render() == Harness(drawing, 4096, view).render());
  }

  TEST_CASE("page_release") {
    auto drawing = make_drawing();
    auto view = make_scale(1, 1);
    auto fresh = Harness(drawing, 16, view);
    fresh.render();
    auto count = fresh.m_renderer.get_tiles().get_page_count();
    auto tiled = Harness(drawing, 16, view);
    for(auto scale : {1.0, 1.5, 2.0, 1.0}) {
      tiled.m_renderer.set_view(make_scale(scale, scale));
      tiled.render();
    }
    REQUIRE(tiled.m_renderer.get_tiles().get_page_count() > count + 2);
    for(auto& offset : {Point(20, 10), Point(0, 0)}) {
      tiled.m_renderer.invalidate(drawing->set_lists(
        {drawing->get_lists()[0], make_foreground(offset)}));
      REQUIRE(tiled.render() == Harness(drawing, 4096, view).render());
      REQUIRE(tiled.m_renderer.get_tiles().get_page_count() <= count + 2);
    }
    tiled.m_renderer.set_view(make_scale(2, 2));
    REQUIRE(tiled.render() ==
      Harness(drawing, 4096, make_scale(2, 2)).render());
  }

  TEST_CASE("prefetching") {
    auto drawing = make_drawing();
    auto view = make_translation(-40, -30) * make_scale(1.5, 1.5);
    auto tiled = Harness(drawing, 16, view);
    auto& tiles = tiled.m_renderer.get_tiles();
    REQUIRE(tiles.is_prefetching());
    tiles.set_prefetching(false);
    REQUIRE(!tiles.is_prefetching());
    auto image = tiled.render();
    REQUIRE(tiles.is_view_complete());
    REQUIRE(tiled.m_renderer.is_complete());
    REQUIRE(image == Harness(drawing, 4096, view).render());
    auto panned = make_translation(-56, -30) * make_scale(1.5, 1.5);
    tiled.m_renderer.set_view(panned);
    tiles.set_budget(std::chrono::nanoseconds(0));
    tiles.set_batch_size(1);
    tiled.m_offscreen.render(SIZE, 1);
    REQUIRE(!tiled.m_renderer.is_complete());
    tiles.set_prefetching(true);
    REQUIRE(tiled.render() == Harness(drawing, 4096, panned).render());
  }

  TEST_CASE("transient_zoom") {
    auto drawing = make_drawing();
    auto tiled = Harness(drawing, 16, make_scale(1, 1));
    tiled.render();
    auto view = make_translation(-30, -20) * make_scale(2, 2);
    auto whole = Harness(drawing, 4096, view).render();
    tiled.m_renderer.set_view(view);
    auto& tiles = tiled.m_renderer.get_tiles();
    tiles.set_transient(true);
    auto scaled = tiled.m_offscreen.render(SIZE, 1);
    REQUIRE(tiled.m_renderer.is_complete());
    REQUIRE(!tiles.is_view_complete());
    REQUIRE(scaled != whole);
    REQUIRE(tiled.m_offscreen.render(SIZE, 1) == scaled);
    tiles.set_transient(false);
    tiles.set_budget(std::chrono::nanoseconds(0));
    tiles.set_batch_size(1);
    REQUIRE(tiled.m_offscreen.render(SIZE, 1) == scaled);
    REQUIRE(!tiled.m_renderer.is_complete());
    REQUIRE(tiled.render() == whole);
  }

  TEST_CASE("background_blur") {
    auto stripes = std::vector<std::shared_ptr<const Path>>();
    for(auto i = 0; i != 10; ++i) {
      stripes.push_back(share(make_rectangle(Rect(20 * i, 0, 10, 160))));
    }
    auto panel = share(make_ellipse(Point(80, 70), 60, 50));
    auto make_list = [&] (Point offset) {
      auto list = std::make_shared<DrawList>();
      for(auto i = 0; i != 10; ++i) {
        list->push_back(FillCommand(stripes[i], Matrix(),
          SolidPaint(make_color(25 * i, 255 - 25 * i, 100))));
      }
      list->push_back(make_fill(make_ellipse(Point(70, 60) + offset, 12, 12),
        make_color(0, 0, 0)));
      list->push_back(
        BackdropBlurCommand(panel, Matrix(), 9, 0.05, std::nullopt));
      return list;
    };
    for(auto& view : {make_scale(1, 1),
        make_translation(3.4, 7.6) * make_scale(1.5, 1.5),
        make_translation(-20, -10) * make_scale(2.5, 2.5),
        make_translation(5.5, 2.25) * make_scale(0.75, 0.75)}) {
      auto drawing = std::make_shared<Drawing>();
      drawing->set_lists({make_list(Point(0, 0))});
      auto tiled = Harness(drawing, 16, view);
      auto whole = Harness(drawing, 4096, view);
      REQUIRE(tiled.render() == whole.render());
      auto damage = drawing->set_lists({make_list(Point(5, 3))});
      tiled.m_renderer.invalidate(damage);
      whole.m_renderer.invalidate(damage);
      auto image = tiled.render();
      REQUIRE(image == whole.render());
      REQUIRE(image == Harness(drawing, 4096, view).render());
    }
  }

  TEST_CASE("rotated_stroke") {
    auto line = make_rectangle(Rect(0, 0, 100, 60));
    auto stroke = FillCommand(share(outline_stroke(line, StrokeGeometry(1,
      StrokeAlignment::CENTER, StrokeCap::BUTT, StrokeJoin::MITER, 4, {}, 0),
      0.01)), make_rotation(75 * std::numbers::pi / 180) *
      make_translation(-50, -30), SolidPaint(make_color(0, 0, 0)));
    stroke.m_stroke = StrokeLine(share(line), 1, StrokeCap::BUTT);
    auto list = std::make_shared<DrawList>();
    list->push_back(stroke);
    auto drawing = std::make_shared<Drawing>();
    drawing->set_lists({list});
    auto view = make_translation(100, 80) * make_scale(1.25, 1.25);
    auto whole = Harness(drawing, 4096, view).render().convertToFormat(
      QImage::Format_RGBA8888);
    auto tiled = Harness(drawing, 16, view).render().convertToFormat(
      QImage::Format_RGBA8888);
    REQUIRE(tiled == whole);
    auto background = static_cast<double>(whole.constScanLine(0)[0]);
    auto width = 1.25 / std::sin(75 * std::numbers::pi / 180);
    for(auto y = 36; y != 145; ++y) {
      auto pixels = whole.constScanLine(y);
      auto x = 0;
      while(x != SIZE.width() && pixels[4 * x] == background) {
        ++x;
      }
      auto coverage = 0.0;
      while(x != SIZE.width() && pixels[4 * x] != background) {
        coverage += (background - pixels[4 * x]) / background;
        ++x;
      }
      CAPTURE(y);
      REQUIRE(std::abs(coverage - width) < 0.15);
    }
  }
}
