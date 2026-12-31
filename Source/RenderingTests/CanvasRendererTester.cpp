#include <array>
#include <cstdlib>
#include <memory>
#include <utility>
#include <doctest/doctest.h>
#include "Rellu/Geometry/Shapes.hpp"
#include "Rellu/Rendering/CanvasRenderer.hpp"
#include "Rellu/Rendering/OffscreenRenderer.hpp"

using namespace Rellu;

namespace {
  auto share(Path path) {
    return std::make_shared<const Path>(std::move(path));
  }

  auto make_adobe_rgb() {
    auto profile = DisplayProfile();
    profile.m_primaries = std::array<std::array<double, 3>, 3>({
      std::array<double, 3>({0.6097412, 0.2052765, 0.1492310}),
      std::array<double, 3>({0.3111267, 0.6256714, 0.0632019}),
      std::array<double, 3>({0.0194702, 0.0608673, 0.7445679})});
    auto curve = ToneCurve(563 / 256.0);
    profile.m_curves = std::array<ToneCurve, 3>({curve, curve, curve});
    return std::make_shared<const DisplayConversion>(profile);
  }

  auto is_near(QColor color, QColor expected) {
    return std::abs(color.red() - expected.red()) <= 1 &&
      std::abs(color.green() - expected.green()) <= 1 &&
      std::abs(color.blue() - expected.blue()) <= 1 &&
      color.alpha() == expected.alpha();
  }

  auto is_filled(const QImage& image, QColor color) {
    for(auto y = 0; y != image.height(); ++y) {
      for(auto x = 0; x != image.width(); ++x) {
        if(image.pixelColor(x, y) != color) {
          return false;
        }
      }
    }
    return true;
  }
}

TEST_SUITE("CanvasRenderer") {
  TEST_CASE("background") {
    auto renderer = CanvasRenderer();
    auto offscreen = OffscreenRenderer(renderer);
    auto image = offscreen.render(QSize(64, 48), 1);
    REQUIRE(image.size() == QSize(64, 48));
    REQUIRE(image.devicePixelRatio() == 1);
    REQUIRE(is_filled(image, CANVAS_BACKGROUND));
    auto scaled = offscreen.render(QSize(129, 97), 2);
    REQUIRE(scaled.size() == QSize(129, 97));
    REQUIRE(scaled.devicePixelRatio() == 2);
    REQUIRE(is_filled(scaled, CANVAS_BACKGROUND));
    REQUIRE(renderer.get_background() == CANVAS_BACKGROUND);
    renderer.set_background(QColor(0, 0, 0, 0));
    REQUIRE(renderer.get_background() == QColor(0, 0, 0, 0));
    REQUIRE(is_filled(offscreen.render(QSize(8, 8), 1), QColor(0, 0, 0, 0)));
  }

  TEST_CASE("draw_list") {
    auto renderer = CanvasRenderer();
    auto list = std::make_shared<DrawList>();
    list->push_back(FillCommand(
      share(make_rectangle(Rect(2, 3, 5, 4))), Matrix(),
      SolidPaint(make_color(255, 0, 0))));
    renderer.set_draw_list(list);
    renderer.set_view(make_translation(1, 2));
    REQUIRE(renderer.get_draw_list() == list);
    REQUIRE(renderer.get_view() == make_translation(1, 2));
    auto offscreen = OffscreenRenderer(renderer);
    auto red = QColor(255, 0, 0);
    auto image = offscreen.render(QSize(16, 16), 1);
    REQUIRE(image.pixelColor(3, 5) == red);
    REQUIRE(image.pixelColor(7, 8) == red);
    REQUIRE(image.pixelColor(2, 5) == CANVAS_BACKGROUND);
    REQUIRE(image.pixelColor(8, 8) == CANVAS_BACKGROUND);
    REQUIRE(image.pixelColor(7, 9) == CANVAS_BACKGROUND);
    auto scaled = offscreen.render(QSize(32, 32), 2);
    REQUIRE(scaled.pixelColor(6, 10) == red);
    REQUIRE(scaled.pixelColor(15, 17) == red);
    REQUIRE(scaled.pixelColor(5, 10) == CANVAS_BACKGROUND);
    REQUIRE(scaled.pixelColor(16, 17) == CANVAS_BACKGROUND);
    renderer.set_view(Matrix());
    auto moved = offscreen.render(QSize(16, 16), 1);
    REQUIRE(moved.pixelColor(2, 3) == red);
    REQUIRE(moved.pixelColor(7, 7) == CANVAS_BACKGROUND);
    renderer.set_draw_list(nullptr);
    REQUIRE(is_filled(offscreen.render(QSize(16, 16), 1), CANVAS_BACKGROUND));
  }

  TEST_CASE("conversion") {
    auto renderer = CanvasRenderer();
    auto list = std::make_shared<DrawList>();
    list->push_back(FillCommand(
      share(make_rectangle(Rect(2, 3, 5, 4))), Matrix(),
      SolidPaint(make_color(255, 0, 0))));
    renderer.set_draw_list(list);
    auto overlay = CanvasOverlay();
    auto box = OverlayShape();
    box.m_center = Point(12, 12);
    box.m_size = Size(4, 4);
    box.m_fill = make_color(255, 0, 0);
    overlay.m_shapes.push_back(box);
    renderer.set_overlay(overlay);
    auto conversion = make_adobe_rgb();
    renderer.set_conversion(conversion);
    REQUIRE(renderer.get_conversion() == conversion);
    auto background = conversion->convert(CANVAS_BACKGROUND);
    REQUIRE(background != CANVAS_BACKGROUND);
    auto red = QColor(255, 0, 0);
    auto converted = QColor(219, 0, 0);
    auto offscreen = OffscreenRenderer(renderer);
    auto image = offscreen.render(QSize(16, 16), 1);
    REQUIRE(is_near(image.pixelColor(3, 4), converted));
    REQUIRE(is_near(image.pixelColor(0, 0), background));
    REQUIRE(image.pixelColor(12, 12) == red);
    offscreen.set_tile_size(8);
    auto regions = offscreen.render(QSize(16, 16), 1);
    REQUIRE(is_near(regions.pixelColor(3, 4), converted));
    REQUIRE(is_near(regions.pixelColor(15, 15), background));
    offscreen.set_tile_size(64);
    auto drawing = std::make_shared<Drawing>();
    drawing->set_lists({list});
    renderer.set_drawing(drawing);
    auto tiles = offscreen.render(QSize(16, 16), 1);
    REQUIRE(is_near(tiles.pixelColor(3, 4), converted));
    REQUIRE(is_near(tiles.pixelColor(0, 0), background));
    REQUIRE(tiles.pixelColor(12, 12) == red);
    renderer.set_conversion(nullptr);
    auto unconverted = offscreen.render(QSize(16, 16), 1);
    REQUIRE(unconverted.pixelColor(3, 4) == red);
    REQUIRE(unconverted.pixelColor(0, 0) == CANVAS_BACKGROUND);
  }

  TEST_CASE("overlay_drawing") {
    auto renderer = CanvasRenderer();
    renderer.set_background(QColor(255, 255, 255));
    renderer.set_view(make_translation(10, 5));
    auto make_fill = [] (const Rect& rect, Color color) {
      return FillCommand(
        share(make_rectangle(rect)), Matrix(), SolidPaint(color));
    };
    auto list = std::make_shared<DrawList>();
    list->push_back(make_fill(Rect(0, 0, 20, 20), make_color(0, 0, 255)));
    auto overlay = CanvasOverlay();
    overlay.m_drawing.push_back(
      make_fill(Rect(4, 2, 12, 6), make_color(255, 0, 0, 0.5)));
    overlay.m_drawing.push_back(
      make_fill(Rect(4, 2, 4, 6), make_color(255, 0, 0)));
    auto box = OverlayShape();
    box.m_center = Point(16, 9);
    box.m_size = Size(2, 2);
    box.m_fill = make_color(0, 255, 0);
    overlay.m_shapes.push_back(box);
    renderer.set_overlay(overlay);
    auto offscreen = OffscreenRenderer(renderer);
    auto require_drawn = [&] (QColor red) {
      auto image = offscreen.render(QSize(40, 30), 1);
      REQUIRE(is_near(image.pixelColor(14, 7), red));
      REQUIRE(is_near(image.pixelColor(17, 12), red));
      REQUIRE(image.pixelColor(16, 9) == QColor(0, 255, 0));
      REQUIRE(image.pixelColor(18, 7).red() > 100);
      REQUIRE(image.pixelColor(18, 7).red() < red.red());
      REQUIRE(image.pixelColor(25, 12).blue() > 100);
      REQUIRE(image.pixelColor(14, 6).red() < 100);
      REQUIRE(image.pixelColor(14, 13).red() < 100);
      REQUIRE(image.pixelColor(26, 12).red() < 100);
      REQUIRE(is_near(image.pixelColor(35, 28), QColor(255, 255, 255)));
    };
    renderer.set_draw_list(list);
    require_drawn(QColor(255, 0, 0));
    auto drawing = std::make_shared<Drawing>();
    drawing->set_lists({list});
    renderer.set_drawing(drawing);
    require_drawn(QColor(255, 0, 0));
    renderer.set_conversion(make_adobe_rgb());
    require_drawn(QColor(219, 0, 0));
    renderer.set_view(make_translation(-30, 5));
    auto image = offscreen.render(QSize(40, 30), 1);
    REQUIRE(is_near(image.pixelColor(5, 7), QColor(255, 255, 255)));
  }
}