#include <algorithm>
#include "Rellu/Tools/AutoPan.hpp"

using namespace Rellu;

namespace {
  double get_speed(double depth) {
    return std::min(AutoPan::RATE * depth, AutoPan::MAXIMUM_SPEED) *
      AutoPan::INTERVAL / 1000;
  }

  double get_axis_step(double position, double length) {
    if(!(length > 2 * AutoPan::REACH)) {
      return 0;
    }
    if(position < AutoPan::REACH) {
      return get_speed(AutoPan::REACH - position);
    } else if(position > length - AutoPan::REACH) {
      return -get_speed(position - (length - AutoPan::REACH));
    }
    return 0;
  }
}

Point AutoPan::get_step(Point position, Size size) {
  return Point(get_axis_step(position.m_x, size.m_width),
    get_axis_step(position.m_y, size.m_height));
}
