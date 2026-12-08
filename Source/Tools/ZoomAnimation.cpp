#include <algorithm>
#include <cmath>
#include "Rellu/Tools/ViewFit.hpp"
#include "Rellu/Tools/ZoomAnimation.hpp"

using namespace Rellu;

double ZoomAnimation::get_wheel_factor(double delta) {
  return std::pow(NOTCH_FACTOR, delta / NOTCH);
}

ZoomAnimation::ZoomAnimation()
  : m_origin(1),
    m_target(1),
    m_is_active(false) {}

bool ZoomAnimation::is_active() const {
  return m_is_active;
}

double ZoomAnimation::get_target() const {
  return m_target;
}

bool ZoomAnimation::zoom(double zoom, double factor) {
  auto from = is_active() ? m_target : zoom;
  auto target = std::clamp(from * factor, MINIMUM_ZOOM, MAXIMUM_ZOOM);
  if(target == from) {
    return false;
  }
  m_origin = zoom;
  m_target = target;
  m_is_active = true;
  return true;
}

double ZoomAnimation::step(double frame) {
  if(!m_is_active || frame >= FRAMES) {
    m_is_active = false;
    return m_target;
  }
  return m_origin *
    std::pow(m_target / m_origin, std::max(frame, 0.0) / FRAMES);
}

void ZoomAnimation::stop() {
  m_is_active = false;
}
