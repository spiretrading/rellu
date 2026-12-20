#include <exception>
#include <memory>
#include <utility>
#include <QEvent>
#include "Rellu/Rendering/Canvas.hpp"

using namespace Rellu;

Canvas::Canvas(QWidget* parent)
  : Canvas(DeviceRecovery(), parent) {}

Canvas::Canvas(DeviceRecovery recovery, QWidget* parent)
    : QRhiWidget(parent),
      m_rhi(nullptr),
      m_has_failed(false),
      m_recovery(std::move(recovery)),
      m_is_color_managed(false),
      m_profile_reader(read_screen_profile) {
  m_retry_timer.setSingleShot(true);
  m_retry_timer.callOnTimeout(this, [this] {
    update();
  });
}

CanvasRenderer& Canvas::get_renderer() {
  return m_renderer;
}

Rect Canvas::get_view_region() const {
  if(m_view_region) {
    return *m_view_region;
  }
  return Rect(0, 0, width(), height());
}

void Canvas::set_view_region(const std::optional<Rect>& region) {
  m_view_region = region;
}

bool Canvas::is_color_managed() const {
  return m_is_color_managed;
}

void Canvas::set_color_managed(bool is_color_managed) {
  if(is_color_managed == m_is_color_managed) {
    return;
  }
  m_is_color_managed = is_color_managed;
  update_conversion();
}

void Canvas::set_profile_reader(ScreenProfileReader reader) {
  m_profile_reader = std::move(reader);
  update_conversion();
}

void Canvas::set_conversion_handler(std::function<void ()> handler) {
  m_conversion_handler = std::move(handler);
}

bool Canvas::event(QEvent* event) {
  auto type = event->type();
  if(type == QEvent::Show || type == QEvent::ScreenChangeInternal ||
      type == QEvent::WindowActivate) {
    update_conversion();
  }
  return QRhiWidget::event(event);
}

void Canvas::initialize(QRhiCommandBuffer* buffer) {
  if(m_rhi == rhi()) {
    return;
  }
  m_renderer.release();
  m_rhi = rhi();
  try {
    m_renderer.initialize(
      *m_rhi, *renderTarget()->renderPassDescriptor(), sampleCount());
  } catch(const std::exception&) {
    m_has_failed = true;
    update();
  }
}

void Canvas::render(QRhiCommandBuffer* buffer) {
  if(m_has_failed) {
    m_has_failed = false;
    m_recovery.fail();
    m_rhi = nullptr;
  }
  auto delay = m_recovery.get_delay();
  if(delay.count() != 0) {
    if(!m_retry_timer.isActive()) {
      m_retry_timer.start(delay);
    }
    buffer->beginPass(renderTarget(), m_renderer.get_background(),
      QRhiDepthStencilClearValue(1, 0));
    buffer->endPass();
    return;
  }
  initialize(buffer);
  if(m_has_failed) {
    return;
  }
  try {
    m_renderer.render(*buffer, *renderTarget(), devicePixelRatio());
  } catch(const std::exception&) {
    m_has_failed = true;
    update();
    return;
  }
  if(!m_renderer.is_complete()) {
    update();
  }
}

void Canvas::releaseResources() {
  if(rhi() && rhi()->isDeviceLost()) {
    m_recovery.fail();
  }
  m_has_failed = false;
  m_renderer.release();
  m_rhi = nullptr;
}

void Canvas::update_conversion() {
  auto profile = std::optional<DisplayProfile>();
  if(m_is_color_managed && m_profile_reader) {
    if(auto display = screen()) {
      profile = m_profile_reader(*display);
    }
  }
  if(profile == m_profile) {
    return;
  }
  m_profile = std::move(profile);
  auto conversion = std::shared_ptr<const DisplayConversion>();
  if(m_profile) {
    conversion = std::make_shared<const DisplayConversion>(*m_profile);
    if(conversion->is_identity()) {
      conversion = nullptr;
    }
  }
  if(conversion || m_renderer.get_conversion()) {
    m_renderer.set_conversion(std::move(conversion));
    update();
    if(m_conversion_handler) {
      m_conversion_handler();
    }
  }
}
