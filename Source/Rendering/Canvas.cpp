#include <exception>
#include <utility>
#include "Rellu/Rendering/Canvas.hpp"

using namespace Rellu;

Canvas::Canvas(QWidget* parent)
  : Canvas(DeviceRecovery(), parent) {}

Canvas::Canvas(DeviceRecovery recovery, QWidget* parent)
    : QRhiWidget(parent),
      m_rhi(nullptr),
      m_has_failed(false),
      m_recovery(std::move(recovery)) {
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
