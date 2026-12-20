#include <QtSystemDetection>
#ifdef Q_OS_WIN
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <doctest/doctest.h>
#include <QCoreApplication>
#include <QEvent>
#include <QImage>
#include <private/qrhiwidget_p.h>
#include <rhi/qrhi_platform.h>
#include "Rellu/Geometry/Shapes.hpp"
#include "Rellu/Rendering/Canvas.hpp"

using namespace Rellu;
using namespace std::chrono;

namespace {
  const auto SIZE = QSize(96, 64);

  class TestCanvas : public Canvas {
    public:
      using Canvas::Canvas;
      using Canvas::render;
  };

  std::unique_ptr<QRhi> make_rhi() {
    auto parameters = QRhiD3D11InitParams();
    return std::unique_ptr<QRhi>(QRhi::create(
      QRhi::D3D11, &parameters, QRhi::PreferSoftwareRenderer));
  }

  bool lose(QRhi& rhi) {
    auto make_texture = [&] {
      return std::unique_ptr<QRhiTexture>(
        rhi.newTexture(QRhiTexture::RGBA8, QSize(64, 64), 1));
    };
    auto source = make_texture();
    auto destination = make_texture();
    if(!source->create() || !destination->create()) {
      return false;
    }
    auto buffer = static_cast<QRhiCommandBuffer*>(nullptr);
    if(rhi.beginOffscreenFrame(&buffer) != QRhi::FrameOpSuccess) {
      return false;
    }
    auto description = QRhiTextureCopyDescription();
    description.setPixelSize(QSize(32, 32));
    description.setSourceTopLeft(QPoint(-16, -16));
    auto batch = rhi.nextResourceUpdateBatch();
    batch->copyTexture(destination.get(), source.get(), description);
    buffer->resourceUpdate(batch);
    rhi.endOffscreenFrame();
    auto created = make_texture()->create();
    return !created && rhi.isDeviceLost();
  }

  struct Window {
    DeviceRecovery::TimePoint m_now;
    std::unique_ptr<QRhi> m_rhi;
    TestCanvas m_canvas;

    Window()
        : m_now(hours(1)),
          m_rhi(make_rhi()),
          m_canvas(DeviceRecovery([this] { return m_now; })) {
      m_canvas.resize(SIZE);
      get_private().rhi = m_rhi.get();
    }

    QRhiWidgetPrivate& get_private() {
      return *static_cast<QRhiWidgetPrivate*>(QWidgetPrivate::get(&m_canvas));
    }

    void replace_device() {
      auto event = QEvent(QEvent::WindowAboutToChangeInternal);
      QCoreApplication::sendEvent(&m_canvas, &event);
      m_rhi = make_rhi();
      get_private().rhi = m_rhi.get();
    }

    QImage paint() {
      auto buffer = static_cast<QRhiCommandBuffer*>(nullptr);
      if(m_rhi->beginOffscreenFrame(&buffer) != QRhi::FrameOpSuccess) {
        return QImage();
      }
      auto is_changed = false;
      auto result = QRhiReadbackResult();
      get_private().ensureTexture(&is_changed);
      if(get_private().colorTexture &&
          (!is_changed || get_private().invokeInitialize(buffer))) {
        m_canvas.render(buffer);
        auto batch = m_rhi->nextResourceUpdateBatch();
        batch->readBackTexture(
          QRhiReadbackDescription(get_private().colorTexture), &result);
        buffer->resourceUpdate(batch);
      }
      m_rhi->endOffscreenFrame();
      auto image = QImage(SIZE, QImage::Format_RGBA8888_Premultiplied);
      if(result.data.size() != image.sizeInBytes()) {
        return QImage();
      }
      std::memcpy(image.bits(), result.data.constData(), result.data.size());
      return image;
    }
  };

  QImage make_image(const QColor& color) {
    auto image = QImage(SIZE, QImage::Format_RGBA8888_Premultiplied);
    image.fill(CANVAS_BACKGROUND);
    for(auto y = 10; y != 30; ++y) {
      for(auto x = 20; x != 60; ++x) {
        image.setPixelColor(x, y, color);
      }
    }
    return image;
  }

  DisplayProfile make_adobe_rgb() {
    auto profile = DisplayProfile();
    profile.m_primaries = std::array<std::array<double, 3>, 3>({
      std::array<double, 3>({0.6097412, 0.2052765, 0.1492310}),
      std::array<double, 3>({0.3111267, 0.6256714, 0.0632019}),
      std::array<double, 3>({0.0194702, 0.0608673, 0.7445679})});
    auto curve = ToneCurve(563 / 256.0);
    profile.m_curves = std::array<ToneCurve, 3>({curve, curve, curve});
    return profile;
  }

  bool is_near(QColor color, QColor expected) {
    return std::abs(color.red() - expected.red()) <= 1 &&
      std::abs(color.green() - expected.green()) <= 1 &&
      std::abs(color.blue() - expected.blue()) <= 1 &&
      color.alpha() == expected.alpha();
  }

  void send(QWidget& widget, QEvent::Type type) {
    auto event = QEvent(type);
    QCoreApplication::sendEvent(&widget, &event);
  }

  std::shared_ptr<Drawing> make_drawing(BlendMode mode) {
    auto list = std::make_shared<DrawList>();
    auto layer = BeginLayerCommand();
    layer.m_blend_mode = mode;
    list->push_back(layer);
    list->push_back(FillCommand(std::make_shared<const Path>(
      make_rectangle(Rect(20, 10, 40, 20))), Matrix(),
      SolidPaint(make_color(255, 0, 0))));
    list->push_back(EndLayerCommand());
    auto drawing = std::make_shared<Drawing>();
    drawing->set_lists({list});
    return drawing;
  }
}

TEST_SUITE("Canvas") {
  TEST_CASE("lost_device") {
    auto window = Window();
    auto& renderer = window.m_canvas.get_renderer();
    renderer.set_drawing(make_drawing(BlendMode::NORMAL));
    window.paint();
    if(!lose(*window.m_rhi)) {
      MESSAGE("Skipped as the device cannot be lost");
      return;
    }
    renderer.set_drawing(make_drawing(BlendMode::MULTIPLY));
    REQUIRE_NOTHROW(window.paint());
    window.replace_device();
    REQUIRE(window.paint() == make_image(QColor(232, 0, 0)));
    for(auto i = 0; i != 3; ++i) {
      REQUIRE(lose(*window.m_rhi));
      window.replace_device();
    }
    REQUIRE(window.paint() == make_image(CANVAS_BACKGROUND));
    window.m_now += milliseconds(3999);
    REQUIRE(window.paint() == make_image(CANVAS_BACKGROUND));
    window.m_now += milliseconds(1);
    REQUIRE(window.paint() == make_image(QColor(232, 0, 0)));
  }

  TEST_CASE("color_managed") {
    auto window = Window();
    auto& canvas = window.m_canvas;
    auto& renderer = canvas.get_renderer();
    renderer.set_drawing(make_drawing(BlendMode::NORMAL));
    auto profile = std::optional<DisplayProfile>(make_adobe_rgb());
    auto reads = 0;
    canvas.set_profile_reader([&] (const QScreen&) {
      ++reads;
      return profile;
    });
    auto changes = 0;
    canvas.set_conversion_handler([&] {
      ++changes;
    });
    REQUIRE(!canvas.is_color_managed());
    REQUIRE(reads == 0);
    REQUIRE(window.paint() == make_image(QColor(255, 0, 0)));
    canvas.set_color_managed(true);
    REQUIRE(canvas.is_color_managed());
    REQUIRE(reads == 1);
    REQUIRE(changes == 1);
    auto conversion = renderer.get_conversion();
    REQUIRE(conversion);
    REQUIRE(conversion->get_profile() == *profile);
    auto image = window.paint();
    auto background = conversion->convert(CANVAS_BACKGROUND);
    REQUIRE(is_near(image.pixelColor(30, 20), QColor(219, 0, 0)));
    REQUIRE(is_near(image.pixelColor(2, 2), background));
    profile = get_srgb_profile();
    send(canvas, QEvent::ScreenChangeInternal);
    REQUIRE(reads == 2);
    REQUIRE(!renderer.get_conversion());
    REQUIRE(window.paint() == make_image(QColor(255, 0, 0)));
    profile = make_adobe_rgb();
    send(canvas, QEvent::WindowActivate);
    REQUIRE(reads == 3);
    auto restored = renderer.get_conversion();
    REQUIRE(restored);
    send(canvas, QEvent::WindowActivate);
    REQUIRE(reads == 4);
    REQUIRE(renderer.get_conversion() == restored);
    REQUIRE(changes == 3);
    profile = std::nullopt;
    send(canvas, QEvent::Show);
    REQUIRE(!renderer.get_conversion());
    profile = make_adobe_rgb();
    send(canvas, QEvent::Show);
    REQUIRE(renderer.get_conversion());
    canvas.set_color_managed(false);
    REQUIRE(!renderer.get_conversion());
    send(canvas, QEvent::WindowActivate);
    REQUIRE(!renderer.get_conversion());
  }
}
#endif
