#ifndef RELLU_TOOLS_AUTO_PAN_HPP
#define RELLU_TOOLS_AUTO_PAN_HPP
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Size.hpp"

namespace Rellu {

  /**
   * Measures the pan Adobe XD makes while a gesture holds the pointer within
   * REACH of or past an edge of the canvas: away from each such edge, at
   * RATE times the pointer's depth within REACH per second, up to
   * MAXIMUM_SPEED, whatever the zoom.
   */
  class AutoPan {
    public:

      /**
       * The distance in logical units from an edge of the canvas within
       * which the view pans.
       */
      static constexpr auto REACH = 17.5;

      /**
       * The speed of the pan in logical units per second for each logical
       * unit the pointer lies within REACH.
       */
      static constexpr auto RATE = 20.0;

      /** The greatest speed of the pan in logical units per second. */
      static constexpr auto MAXIMUM_SPEED = 320.0;

      /** The interval between the steps of the pan in milliseconds. */
      static constexpr auto INTERVAL = 16;

      /**
       * Returns the translation of the view in one step of the pan.
       * @param position The pointer's position in logical units.
       * @param size The size of the canvas in logical units.
       * @return The translation in logical units, zero if the view does not
       *         pan.
       */
      static Point get_step(Point position, Size size);
  };
}

#endif
