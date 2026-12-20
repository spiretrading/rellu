#include <array>
#include <memory>
#include <doctest/doctest.h>
#include <QImage>
#include <QPainter>
#include "Rellu/Ui/DisplayColors.hpp"

using namespace Rellu;

namespace {
  DisplayConversion make_adobe_rgb() {
    auto profile = DisplayProfile();
    profile.m_primaries = std::array<std::array<double, 3>, 3>({
      std::array<double, 3>({0.6097412, 0.2052765, 0.1492310}),
      std::array<double, 3>({0.3111267, 0.6256714, 0.0632019}),
      std::array<double, 3>({0.0194702, 0.0608673, 0.7445679})});
    auto curve = ToneCurve(563 / 256.0);
    profile.m_curves = std::array<ToneCurve, 3>({curve, curve, curve});
    return DisplayConversion(profile);
  }

  QImage paint(double ratio, const DisplayConversion* conversion) {
    auto image = QImage(static_cast<int>(10 * ratio),
      static_cast<int>(10 * ratio), QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(ratio);
    image.fill(Qt::white);
    auto painter = QPainter(&image);
    paint_for_display(painter, QRectF(2, 2, 4, 4), conversion,
      [] (QPainter& painter) {
        painter.fillRect(QRectF(2, 2, 4, 4), QColor(255, 0, 0));
      });
    painter.end();
    return image;
  }
}

TEST_SUITE("DisplayColors") {
  TEST_CASE("to_display") {
    auto conversion = make_adobe_rgb();
    REQUIRE(to_display(QColor(255, 0, 0), nullptr) == QColor(255, 0, 0));
    REQUIRE(to_display(QColor(255, 0, 0), &conversion).rgba() ==
      QColor(219, 0, 0).rgba());
    REQUIRE(to_display(QColor(255, 0, 0, 128), &conversion).rgba() ==
      QColor(219, 0, 0, 128).rgba());
    REQUIRE(to_display(QColor(255, 0, 0, 0), &conversion) ==
      QColor(255, 0, 0, 0));
    REQUIRE(!to_display(QColor(), &conversion).isValid());
  }

  TEST_CASE("paint_for_display") {
    auto conversion = make_adobe_rgb();
    auto plain = paint(1, nullptr);
    REQUIRE(plain.pixelColor(3, 3) == QColor(255, 0, 0));
    auto converted = paint(1, &conversion);
    REQUIRE(converted.pixelColor(2, 2) == QColor(219, 0, 0));
    REQUIRE(converted.pixelColor(5, 5) == QColor(219, 0, 0));
    REQUIRE(converted.pixelColor(1, 1) == QColor(255, 255, 255));
    REQUIRE(converted.pixelColor(6, 6) == QColor(255, 255, 255));
    auto scaled = paint(2, &conversion);
    REQUIRE(scaled.pixelColor(4, 4) == QColor(219, 0, 0));
    REQUIRE(scaled.pixelColor(11, 11) == QColor(219, 0, 0));
    REQUIRE(scaled.pixelColor(3, 3) == QColor(255, 255, 255));
    REQUIRE(scaled.pixelColor(12, 12) == QColor(255, 255, 255));
  }
}
