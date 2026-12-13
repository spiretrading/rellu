#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include "Rellu/Tools/ViewFit.hpp"
#include "Rellu/Tools/ZoomAnimation.hpp"

using namespace Rellu;

namespace {
  constexpr auto PRESETS = std::array<double, 21>({0.025, 0.05, 0.1, 0.15,
    0.25, 0.33, 0.5, 0.75, 1, 1.5, 2, 3, 4, 5, 6, 7, 8, 12, 16, 32, 64});
  constexpr auto TOLERANCE = 1E-9;
}

double ZoomAnimation::get_wheel_factor(double delta) {
  return std::pow(NOTCH_FACTOR, delta / NOTCH);
}

double ZoomAnimation::get_next_preset(double zoom) {
  auto preset = std::ranges::upper_bound(PRESETS, zoom * (1 + TOLERANCE));
  if(preset == PRESETS.end()) {
    return zoom;
  }
  return *preset;
}

double ZoomAnimation::get_previous_preset(double zoom) {
  auto preset = std::ranges::lower_bound(PRESETS, zoom * (1 - TOLERANCE));
  if(preset == PRESETS.begin()) {
    return zoom;
  }
  return *std::prev(preset);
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
  return animate(zoom,
    std::clamp(get_start(zoom) * factor, MINIMUM_ZOOM, MAXIMUM_ZOOM));
}

bool ZoomAnimation::zoom_in(double zoom) {
  return animate(zoom, get_next_preset(get_start(zoom)));
}

bool ZoomAnimation::zoom_out(double zoom) {
  return animate(zoom, get_previous_preset(get_start(zoom)));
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

double ZoomAnimation::get_start(double zoom) const {
  if(is_active()) {
    return m_target;
  }
  return zoom;
}

bool ZoomAnimation::animate(double zoom, double target) {
  if(target == get_start(zoom)) {
    return false;
  }
  m_origin = zoom;
  m_target = target;
  m_is_active = true;
  return true;
}
