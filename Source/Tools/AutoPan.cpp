#include "Rellu/Tools/AutoPan.hpp"

using namespace Rellu;

namespace {
  double get_axis_step(double position, double length) {
    if(!(length > 2 * AutoPan::REACH)) {
      return 0;
    }
    auto step = AutoPan::SPEED * AutoPan::INTERVAL / 1000;
    if(position < AutoPan::REACH) {
      return step;
    } else if(position > length - AutoPan::REACH) {
      return -step;
    }
    return 0;
  }
}

Point AutoPan::get_step(Point position, Size size) {
  return Point(get_axis_step(position.m_x, size.m_width),
    get_axis_step(position.m_y, size.m_height));
}
