#ifndef RELLU_TOOLS_SHAPE_TOOL_HPP
#define RELLU_TOOLS_SHAPE_TOOL_HPP
#include <memory>
#include "Rellu/Tools/DrawTool.hpp"

namespace Rellu {

  /** Lists the kinds of shape the ShapeTool draws. */
  enum class ShapeKind : unsigned char {

    /** A rectangle, named Rectangle. */
    RECTANGLE,

    /** An ellipse, named Ellipse. */
    ELLIPSE,

    /** A polygon of three corners, named Polygon. */
    POLYGON,

    /** A straight line, named Line. */
    LINE
  };

  /**
   * Draws shapes as Adobe XD's rectangle, ellipse, polygon and line tools
   * do, in the container entered as find_drawing_parent finds, the artboard
   * under the start of the drag or on the pasteboard, a shape drawn in a
   * stack taking the place in it its position calls for once drawn,
   * styled as XD styles them and named after their kind with the next
   * number free, such as Rectangle 1. Shift draws a square, circle or
   * regular polygon, or constrains a line as constrain_drag does, and Alt
   * draws from the center. The ends of a line snap as the snap service's
   * snap_line snaps them, a constrained line keeping its angle, and then
   * land on the center of the pixel they lie in, as the centered stroke a
   * line is drawn with calls for, or on the nearest whole pixel when its
   * start snapped to a grid. While a polygon is drawn, Up and Down add and
   * remove a corner, from 3 to 100, and Right and Left raise and lower its
   * star ratio by STAR_RATIO_STEP, from 10% to 100%.
   */
  class ShapeTool : public DrawTool {
    public:

      /** The number of corners a polygon is drawn with. */
      static constexpr auto POLYGON_CORNER_COUNT = 3;

      /** The least star ratio the arrow keys give a polygon drawn. */
      static constexpr auto MINIMUM_STAR_RATIO = 10.0;

      /** The change in star ratio of an arrow key drawing a polygon. */
      static constexpr auto STAR_RATIO_STEP = 10.0;

      /**
       * Constructs a ShapeTool.
       * @param kind The kind of shape drawn.
       */
      explicit ShapeTool(ShapeKind kind);

      /** Returns the kind of shape drawn. */
      ShapeKind get_kind() const;

      bool key_press(ToolContext& context, const KeyEvent& event) override;

    protected:
      std::unique_ptr<Command> make_command(ToolContext& context,
        NodeHeader header, Point start, Point end,
        Qt::KeyboardModifiers modifiers) override;
      Point snap_end(ToolContext& context, Point end,
        Qt::KeyboardModifiers modifiers) override;

    private:
      ShapeKind m_kind;
      int m_corner_count;
      double m_star_ratio;
  };
}

#endif
