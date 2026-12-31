#include <memory>
#include <doctest/doctest.h>
#include "Rellu/Rendering/CanvasRenderer.hpp"
#include "Rellu/Rendering/OffscreenRenderer.hpp"

using namespace Rellu;

namespace {
  const auto WHITE = QColor(255, 255, 255);
  const auto BLACK = QColor(0, 0, 0);
  const auto RED = QColor(255, 0, 0);
  const auto BLUE = QColor(0, 0, 255);

  CanvasOverlay make_overlay() {
    auto overlay = CanvasOverlay();
    overlay.m_shapes.push_back(make_overlay_line(
      Point(2, 5), Point(12, 5), 1, make_color(0, 0, 0)));
    overlay.m_shapes.push_back(make_overlay_line(
      Point(5, 10), Point(5, 14), 1, make_color(0, 0, 0)));
    auto box = OverlayShape();
    box.m_center = Point(20, 20);
    box.m_size = Size(10, 10);
    box.m_fill = make_color(255, 0, 0);
    box.m_stroke = make_color(0, 0, 255);
    box.m_stroke_width = 1;
    overlay.m_shapes.push_back(box);
    auto image = std::make_shared<QImage>(2, 2, QImage::Format_RGBA8888);
    image->fill(QColor(0, 255, 0));
    overlay.m_images.push_back(OverlayImage(image, Point(30.4, 2)));
    return overlay;
  }
}

TEST_SUITE("OverlayRenderer") {
  TEST_CASE("render") {
    auto renderer = CanvasRenderer();
    renderer.set_background(WHITE);
    renderer.set_overlay(make_overlay());
    REQUIRE(renderer.get_overlay().m_shapes.size() == 3);
    auto offscreen = OffscreenRenderer(renderer);
    auto image = offscreen.render(QSize(40, 40), 1);
    for(auto x = 2; x != 12; ++x) {
      REQUIRE(image.pixelColor(x, 5) == BLACK);
    }
    REQUIRE(image.pixelColor(1, 5) == WHITE);
    REQUIRE(image.pixelColor(12, 5) == WHITE);
    REQUIRE(image.pixelColor(6, 4) == WHITE);
    REQUIRE(image.pixelColor(6, 6) == WHITE);
    REQUIRE(image.pixelColor(5, 10) == BLACK);
    REQUIRE(image.pixelColor(5, 13) == BLACK);
    REQUIRE(image.pixelColor(4, 12) == WHITE);
    REQUIRE(image.pixelColor(6, 12) == WHITE);
    REQUIRE(image.pixelColor(15, 20) == BLUE);
    REQUIRE(image.pixelColor(16, 20) == RED);
    REQUIRE(image.pixelColor(23, 23) == RED);
    REQUIRE(image.pixelColor(24, 20) == BLUE);
    REQUIRE(image.pixelColor(25, 20) == WHITE);
    REQUIRE(image.pixelColor(30, 2) == QColor(0, 255, 0));
    REQUIRE(image.pixelColor(31, 3) == QColor(0, 255, 0));
    REQUIRE(image.pixelColor(32, 2) == WHITE);
    auto scaled = offscreen.render(QSize(80, 80), 2);
    REQUIRE(scaled.pixelColor(10, 9) == BLACK);
    REQUIRE(scaled.pixelColor(10, 10) == BLACK);
    REQUIRE(scaled.pixelColor(10, 8) == WHITE);
    REQUIRE(scaled.pixelColor(10, 11) == WHITE);
    REQUIRE(scaled.pixelColor(30, 40) == BLUE);
    REQUIRE(scaled.pixelColor(31, 40) == BLUE);
    REQUIRE(scaled.pixelColor(32, 40) == RED);
    REQUIRE(scaled.pixelColor(61, 4) == QColor(0, 255, 0));
    renderer.set_overlay(CanvasOverlay());
    auto cleared = offscreen.render(QSize(40, 40), 1);
    REQUIRE(cleared.pixelColor(5, 5) == WHITE);
    REQUIRE(cleared.pixelColor(20, 20) == WHITE);
  }

  TEST_CASE("backdrop") {
    auto renderer = CanvasRenderer();
    renderer.set_background(WHITE);
    auto overlay = CanvasOverlay();
    REQUIRE(overlay.is_empty());
    overlay.m_backdrop.push_back(make_overlay_line(
      Point(2, 5), Point(30, 5), 1, make_color(255, 0, 0)));
    REQUIRE(!overlay.is_empty());
    auto image = std::make_shared<QImage>(10, 10, QImage::Format_RGBA8888);
    image->fill(BLUE);
    overlay.m_images.push_back(OverlayImage(image, Point(10, 0)));
    overlay.m_shapes.push_back(make_overlay_line(
      Point(2, 7), Point(30, 7), 1, make_color(0, 0, 0)));
    renderer.set_overlay(std::move(overlay));
    auto offscreen = OffscreenRenderer(renderer);
    auto rendered = offscreen.render(QSize(40, 40), 1);
    REQUIRE(rendered.pixelColor(5, 5) == RED);
    REQUIRE(rendered.pixelColor(15, 5) == BLUE);
    REQUIRE(rendered.pixelColor(25, 5) == RED);
    REQUIRE(rendered.pixelColor(5, 7) == BLACK);
    REQUIRE(rendered.pixelColor(15, 7) == BLACK);
  }

  TEST_CASE("stretched_image") {
    auto renderer = CanvasRenderer();
    renderer.set_background(WHITE);
    auto overlay = CanvasOverlay();
    auto image = std::make_shared<QImage>(1, 1, QImage::Format_RGBA8888);
    image->fill(BLUE);
    overlay.m_images.push_back(
      OverlayImage(image, Point(4, 6), Size(10, 5)));
    renderer.set_overlay(std::move(overlay));
    auto offscreen = OffscreenRenderer(renderer);
    auto rendered = offscreen.render(QSize(40, 40), 2);
    REQUIRE(rendered.pixelColor(8, 12) == BLUE);
    REQUIRE(rendered.pixelColor(27, 21) == BLUE);
    REQUIRE(rendered.pixelColor(28, 21) == WHITE);
    REQUIRE(rendered.pixelColor(27, 22) == WHITE);
    REQUIRE(rendered.pixelColor(7, 12) == WHITE);
  }

  TEST_CASE("transformed_image") {
    auto renderer = CanvasRenderer();
    renderer.set_background(WHITE);
    auto overlay = CanvasOverlay();
    auto image = std::make_shared<QImage>(4, 2, QImage::Format_RGBA8888);
    image->fill(BLUE);
    for(auto y = 0; y != 2; ++y) {
      image->setPixelColor(0, y, RED);
      image->setPixelColor(1, y, RED);
    }
    auto entry = OverlayImage(image);
    entry.m_transform = Matrix(0, 5, -5, 0, 20, 4);
    overlay.m_images.push_back(std::move(entry));
    renderer.set_overlay(std::move(overlay));
    auto offscreen = OffscreenRenderer(renderer);
    auto rendered = offscreen.render(QSize(60, 60), 2);
    REQUIRE(rendered.pixelColor(20, 8) == RED);
    REQUIRE(rendered.pixelColor(39, 12) == RED);
    REQUIRE(rendered.pixelColor(20, 47) == BLUE);
    REQUIRE(rendered.pixelColor(39, 40) == BLUE);
    REQUIRE(rendered.pixelColor(30, 7) == WHITE);
    REQUIRE(rendered.pixelColor(30, 48) == WHITE);
    REQUIRE(rendered.pixelColor(19, 20) == WHITE);
    REQUIRE(rendered.pixelColor(40, 20) == WHITE);
  }
}
