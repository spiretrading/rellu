#ifndef RELLU_GEOMETRY_SUBDIVISION_HPP
#define RELLU_GEOMETRY_SUBDIVISION_HPP
#include "Rellu/Geometry/Point.hpp"

namespace Rellu::Details {

  /**
   * Returns the number of lines approximating a cubic Bezier curve when its
   * parameter is divided evenly.
   * @param start The curve's start.
   * @param first The curve's first control point.
   * @param second The curve's second control point.
   * @param end The curve's end.
   * @param tolerance The maximum distance, which must be positive, between
   *        the curve and the lines.
   */
  int count_subdivisions(Point start, Point first, Point second, Point end,
    double tolerance);
}

#endif
