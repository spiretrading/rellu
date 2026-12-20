#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <vector>
#include <doctest/doctest.h>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QImage>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPixmap>
#include <QRect>
#include <QSize>
#include <QSizeF>
#include <QToolButton>
#include "Rellu/Ui/ColorPicker.hpp"
#include "Rellu/Ui/DisplayColors.hpp"

using namespace Rellu;

namespace {
  QLineEdit& get_field(ColorPicker& picker, const QString& name) {
    auto found = static_cast<QLineEdit*>(nullptr);
    for(auto field : picker.findChildren<QLineEdit*>()) {
      if(field->accessibleName() == name) {
        found = field;
      }
    }
    REQUIRE(found);
    return *found;
  }

  void enter(ColorPicker& picker, const QString& name, const QString& text) {
    auto& field = get_field(picker, name);
    field.setText(text);
    Q_EMIT field.editingFinished();
  }

  QToolButton& get_button(ColorPicker& picker, const QString& name) {
    auto found = static_cast<QToolButton*>(nullptr);
    for(auto button : picker.findChildren<QToolButton*>()) {
      if(button->accessibleName() == name) {
        found = button;
      }
    }
    REQUIRE(found);
    return *found;
  }

  QImage render(QWidget& widget, double ratio) {
    auto size = QSizeF(widget.size()) * ratio;
    auto pixmap = QPixmap(static_cast<int>(std::lround(size.width())),
      static_cast<int>(std::lround(size.height())));
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::black);
    widget.render(&pixmap);
    return pixmap.toImage();
  }

  std::shared_ptr<const DisplayConversion> make_adobe_rgb() {
    auto profile = DisplayProfile();
    profile.m_primaries = std::array<std::array<double, 3>, 3>({
      std::array<double, 3>({0.6097412, 0.2052765, 0.1492310}),
      std::array<double, 3>({0.3111267, 0.6256714, 0.0632019}),
      std::array<double, 3>({0.0194702, 0.0608673, 0.7445679})});
    auto curve = ToneCurve(563 / 256.0);
    profile.m_curves = std::array<ToneCurve, 3>({curve, curve, curve});
    return std::make_shared<const DisplayConversion>(profile);
  }

  bool is_near(QColor color, QColor expected) {
    return std::abs(color.red() - expected.red()) <= 1 &&
      std::abs(color.green() - expected.green()) <= 1 &&
      std::abs(color.blue() - expected.blue()) <= 1;
  }


  QRect find_ink(const QImage& image, const QColor& color) {
    auto ink = QRect();
    for(auto y = 0; y != image.height(); ++y) {
      for(auto x = 0; x != image.width(); ++x) {
        if(image.pixelColor(x, y) == color) {
          ink |= QRect(x, y, 1, 1);
        }
      }
    }
    return ink;
  }
}

TEST_SUITE("ColorPicker") {
  TEST_CASE("solid") {
    auto picker = ColorPicker();
    auto fills = std::vector<Fill>();
    picker.set_change_handler([&] (const auto& fill) {
      fills.push_back(fill);
    });
    picker.set_fill(SolidFill(make_color(52, 120, 246)));
    REQUIRE(fills.empty());
    REQUIRE(get_field(picker, "Hex").text() == "#3478F6");
    REQUIRE(get_field(picker, "Opacity").text() == "100%");
    enter(picker, "Hex", "#FF0000");
    REQUIRE(fills.size() == 1);
    REQUIRE(fills.back() == Fill(SolidFill(make_color(255, 0, 0))));
    enter(picker, "Opacity", "50%");
    REQUIRE(fills.back() == Fill(SolidFill(make_color(255, 0, 0, 0.5))));
    picker.set_model(ColorModel::RGB);
    REQUIRE(get_field(picker, "Red").text() == "255");
    enter(picker, "Green", "128");
    REQUIRE(fills.back() == Fill(SolidFill(make_color(255, 128, 0, 0.5))));
    picker.set_model(ColorModel::HSB);
    REQUIRE(get_field(picker, "Red").text() == "30");
    REQUIRE(get_field(picker, "Green").text() == "100");
    REQUIRE(get_field(picker, "Blue").text() == "100");
  }

  TEST_CASE("model") {
    auto picker = ColorPicker();
    auto models = std::vector<ColorModel>();
    picker.set_model_handler([&] (auto model) {
      models.push_back(model);
    });
    picker.set_model(ColorModel::RGB);
    REQUIRE(models.empty());
    auto box = static_cast<QComboBox*>(nullptr);
    for(auto candidate : picker.findChildren<QComboBox*>()) {
      if(candidate->accessibleName() == "Color Model") {
        box = candidate;
      }
    }
    REQUIRE(box);
    REQUIRE(box->currentIndex() == 1);
    Q_EMIT box->activated(2);
    REQUIRE(picker.get_model() == ColorModel::HSB);
    REQUIRE(models == std::vector{ColorModel::HSB});
    picker.apply_model(ColorModel::HEX);
    REQUIRE(models == std::vector{ColorModel::HSB, ColorModel::HEX});
  }

  TEST_CASE("gradient") {
    auto picker = ColorPicker();
    auto fill = Fill();
    picker.set_change_handler([&] (const auto& changed) {
      fill = changed;
    });
    picker.set_fill(SolidFill(make_color(255, 0, 0)));
    picker.apply_type(1);
    auto linear = std::get<GradientFill>(fill);
    REQUIRE(std::holds_alternative<LinearGradient>(linear.m_geometry));
    REQUIRE(linear.m_stops.size() == 2);
    REQUIRE(std::get<LinearGradient>(linear.m_geometry) ==
      LinearGradient(Point(0.5, 0), Point(0.5, 1)));
    REQUIRE(linear.m_stops[0].m_color == make_color(255, 0, 0));
    REQUIRE(linear.m_stops[1].m_color == make_color(128, 0, 0));
    picker.set_stop(1);
    picker.apply_color(make_color(0, 0, 255));
    REQUIRE(std::get<GradientFill>(fill).m_stops[1].m_color ==
      make_color(0, 0, 255));
    picker.apply_type(2);
    auto radial = std::get<GradientFill>(fill);
    REQUIRE(std::holds_alternative<RadialGradient>(radial.m_geometry));
    REQUIRE(radial.m_stops[1].m_color == make_color(0, 0, 255));
    picker.apply_type(3);
    auto angular = std::get<GradientFill>(fill);
    REQUIRE(angular.m_geometry == GradientGeometry(AngularGradient()));
    REQUIRE(angular.m_stops == radial.m_stops);
    picker.apply_type(0);
    REQUIRE(fill == Fill(SolidFill(make_color(255, 0, 0))));
    picker.set_gradient_enabled(false);
    REQUIRE(!picker.is_gradient_enabled());
  }

  TEST_CASE("default_stops") {
    auto stops = make_default_stops(make_color(255, 255, 255));
    REQUIRE(stops.size() == 2);
    REQUIRE(stops[0] == GradientStop(0, make_color(255, 255, 255)));
    REQUIRE(stops[1] == GradientStop(1, make_color(0x80, 0x80, 0x80)));
    REQUIRE(make_default_stops(make_color(51, 100, 7, 0.5))[1].m_color ==
      make_color(26, 50, 4, 0.5));
  }

  TEST_CASE("image_fill") {
    auto picker = ColorPicker();
    auto fill = Fill();
    picker.set_change_handler([&] (const auto& changed) {
      fill = changed;
    });
    auto image = ImageFill();
    image.m_image = generate_node_id();
    picker.set_fill(image);
    REQUIRE(picker.get_color() == make_color(255, 255, 255));
    REQUIRE(get_field(picker, "Hex").text() == "#FFFFFF");
    auto type = static_cast<QComboBox*>(nullptr);
    for(auto box : picker.findChildren<QComboBox*>()) {
      if(box->accessibleName() == "Fill Type") {
        type = box;
      }
    }
    REQUIRE(type);
    REQUIRE(type->count() == 4);
    REQUIRE(type->currentText() == "Solid Color");
    enter(picker, "Hex", "#00FF00");
    REQUIRE(fill == Fill(SolidFill(make_color(0, 255, 0))));
  }

  TEST_CASE("swatches") {
    auto picker = ColorPicker();
    auto fill = Fill();
    auto added = Color();
    picker.set_change_handler([&] (const auto& changed) {
      fill = changed;
    });
    picker.set_add_handler([&] (const auto& value) {
      added = value;
    });
    picker.set_swatches({make_color(9, 9, 9)});
    picker.set_fill(SolidFill(make_color(1, 2, 3, 0.5)));
    auto add = static_cast<QToolButton*>(nullptr);
    auto swatch = static_cast<QToolButton*>(nullptr);
    for(auto button : picker.findChildren<QToolButton*>()) {
      if(button->accessibleName() == "Add to Assets") {
        add = button;
      } else if(button->accessibleName() == "#090909") {
        swatch = button;
      }
    }
    REQUIRE(add);
    REQUIRE(swatch);
    REQUIRE(add->isEnabled());
    add->click();
    REQUIRE(added == make_color(1, 2, 3, 0.5));
    swatch->click();
    REQUIRE(fill == Fill(SolidFill(make_color(9, 9, 9))));
  }

  TEST_CASE("add_swatch_button") {
    auto picker = ColorPicker();
    picker.set_add_handler([] (const auto&) {});
    auto blue = QColor(0, 102, 255);
    picker.set_swatches({make_color(0, 102, 255), make_color(245, 245, 245),
      make_color(240, 240, 240)});
    picker.show();
    QCoreApplication::processEvents();
    auto& add = get_button(picker, "Add to Assets");
    auto& brand = get_button(picker, "#0066FF");
    auto& paper = get_button(picker, "#F5F5F5");
    auto& mist = get_button(picker, "#F0F0F0");
    REQUIRE(add.size() == QSize(32, 32));
    REQUIRE(brand.size() == QSize(32, 32));
    REQUIRE(brand.x() - add.x() == 34);
    REQUIRE(brand.y() == add.y());
    auto white = QColor(0xFF, 0xFF, 0xFF);
    auto border = QColor(0xEA, 0xEA, 0xEA);
    auto plus = QColor(0x66, 0x66, 0x66);
    for(auto ratio : {1.0, 1.25, 1.5, 2.0}) {
      auto image = render(add, ratio);
      auto edge = static_cast<int>(std::max(1L, std::lround(ratio)));
      auto weight = std::max(1L, std::lround(4 * ratio / 3));
      auto ink = find_ink(image, plus);
      REQUIRE(ink.width() == ink.height());
      REQUIRE(std::abs(ink.left() - (image.width() - 1 - ink.right())) <= 1);
      auto count = 0;
      auto is_crisp = true;
      for(auto y = 0; y != image.height(); ++y) {
        for(auto x = 0; x != image.width(); ++x) {
          auto color = image.pixelColor(x, y);
          if(x < edge || y < edge || x >= image.width() - edge ||
              y >= image.height() - edge) {
            is_crisp &= color == border;
          } else if(color == plus) {
            ++count;
          } else {
            is_crisp &= color == white;
          }
        }
      }
      REQUIRE(is_crisp);
      REQUIRE(count == 2 * ink.width() * weight - weight * weight);
      auto bounds = QRect(QPoint(0, 0), image.size());
      REQUIRE(find_ink(render(brand, ratio), blue) == bounds);
      REQUIRE(find_ink(render(mist, ratio), QColor(240, 240, 240)) == bounds);
      auto light = render(paper, ratio);
      REQUIRE(find_ink(light, border).size() == bounds.size());
      REQUIRE(find_ink(light, QColor(245, 245, 245)) ==
        bounds.adjusted(edge, edge, -edge, -edge));
    }
    REQUIRE(find_ink(render(add, 1.5), plus) == QRect(17, 20, 14, 14));
    add.setAttribute(Qt::WA_UnderMouse);
    auto hovered = render(add, 1.5);
    REQUIRE(hovered.pixelColor(1, 24) == QColor(0xD3, 0xD3, 0xD3));
    REQUIRE(hovered.pixelColor(2, 24) == white);
    REQUIRE(find_ink(hovered, plus) == QRect(17, 20, 14, 14));
    add.setDown(true);
    auto pressed = render(add, 1.5);
    REQUIRE(pressed.pixelColor(1, 24) == QColor(0xD3, 0xD3, 0xD3));
    REQUIRE(pressed.pixelColor(2, 24) == QColor(0xE6, 0xE6, 0xE6));
    REQUIRE(pressed.pixelColor(3, 24) == white);
    REQUIRE(find_ink(pressed, QColor(0x3F, 0x3F, 0x3F)) ==
      QRect(17, 20, 14, 14));
    add.setDown(false);
    picker.hide();
  }

  TEST_CASE("key_handler") {
    auto picker = ColorPicker();
    auto keys = std::vector<int>();
    picker.set_key_handler([&] (const auto& event) {
      keys.push_back(event.key());
      return event.key() != Qt::Key_A;
    });
    for(auto key : {Qt::Key_Left, Qt::Key_Delete, Qt::Key_A}) {
      auto event = QKeyEvent(QEvent::KeyPress, key, Qt::NoModifier);
      QCoreApplication::sendEvent(&picker, &event);
      REQUIRE(event.isAccepted() == (key != Qt::Key_A));
    }
    REQUIRE(keys == std::vector<int>({Qt::Key_Left, Qt::Key_Delete,
      Qt::Key_A}));
    auto tab = QKeyEvent(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QCoreApplication::sendEvent(&picker, &tab);
    REQUIRE(keys.size() == 3);
    auto& hex = get_field(picker, "Hex");
    hex.setFocus();
    REQUIRE(picker.focusWidget() == &hex);
    auto removal =
      QKeyEvent(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
    QCoreApplication::sendEvent(&picker, &removal);
    REQUIRE(keys.size() == 3);
    auto presses = 0;
    picker.set_canvas_handler([&] (auto event, auto) {
      presses += event == ColorPicker::CanvasEvent::PRESS;
      return true;
    });
    auto press = QMouseEvent(QEvent::MouseButtonPress, QPointF(-10, -10),
      QPointF(-10, -10), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&picker, &press);
    REQUIRE(presses == 1);
    REQUIRE(!picker.focusWidget());
  }

  TEST_CASE("canvas_press") {
    auto picker = ColorPicker();
    auto is_handle = true;
    picker.set_canvas_handler([&] (auto, auto) {
      return is_handle;
    });
    picker.show();
    auto press = [&] {
      auto event = QMouseEvent(QEvent::MouseButtonPress, QPointF(-10, -10),
        picker.mapToGlobal(QPointF(-10, -10)), Qt::LeftButton,
        Qt::LeftButton, Qt::NoModifier);
      QCoreApplication::sendEvent(&picker, &event);
      auto release = QMouseEvent(QEvent::MouseButtonRelease,
        QPointF(-10, -10), picker.mapToGlobal(QPointF(-10, -10)),
        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
      QCoreApplication::sendEvent(&picker, &release);
    };
    press();
    REQUIRE(picker.isVisible());
    is_handle = false;
    press();
    REQUIRE(!picker.isVisible());
  }

  TEST_CASE("display_conversion") {
    auto picker = ColorPicker();
    auto red = make_color(255, 0, 0);
    picker.set_fill(GradientFill(LinearGradient(Point(0.5, 0), Point(0.5, 1)),
      {GradientStop(0, red), GradientStop(1, red)}));
    picker.set_swatches({make_color(0, 0, 255)});
    picker.adjustSize();
    auto conversion = make_adobe_rgb();
    REQUIRE(!picker.get_display_conversion());
    auto& square = *picker.findChild<QWidget*>("saturation_square");
    auto& hue = *picker.findChild<QWidget*>("hue_slider");
    auto& alpha = *picker.findChild<QWidget*>("alpha_slider");
    auto& bar = *picker.findChild<QWidget*>("gradient_bar");
    auto& swatch = get_button(picker, "#0000FF");
    auto square_before = render(square, 1);
    auto hue_before = render(hue, 1);
    auto alpha_before = render(alpha, 1);
    auto bar_before = render(bar, 1);
    auto swatch_before = render(swatch, 1);
    picker.set_display_conversion(conversion);
    REQUIRE(picker.get_display_conversion() == conversion);
    auto& converted_swatch = get_button(picker, "#0000FF");
    auto check = [&] (QWidget& widget, const QImage& before, QPoint point) {
      auto after = render(widget, 1).pixelColor(point);
      return is_near(after, to_display(before.pixelColor(point),
        conversion.get())) && after != before.pixelColor(point);
    };
    REQUIRE(check(square, square_before, QPoint(4, square.height() / 2)));
    REQUIRE(check(hue, hue_before, QPoint(hue.width() / 2, 2)));
    auto middle = QPoint(alpha.width() / 2, alpha.height() / 2);
    auto translucent = render(alpha, 1).pixelColor(middle);
    REQUIRE(translucent.red() < alpha_before.pixelColor(middle).red());
    REQUIRE(check(bar, bar_before, QPoint(bar.width() / 2, 12)));
    REQUIRE(check(converted_swatch, swatch_before,
      QPoint(swatch.width() / 2, swatch.height() / 2)));
    REQUIRE(get_field(picker, "Hex").text() == "#FF0000");
    REQUIRE(picker.get_color() == red);
    picker.set_display_conversion(nullptr);
    REQUIRE(render(square, 1) == square_before);
    REQUIRE(render(bar, 1) == bar_before);
  }
}