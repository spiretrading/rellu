#ifndef RELLU_TOOLS_SNAP_SERVICE_HPP
#define RELLU_TOOLS_SNAP_SERVICE_HPP
#include <cmath>
#include <optional>
#include <vector>
#include <Qt>
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Geometry/Size.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Rendering/CanvasOverlay.hpp"

namespace Rellu {

  /** Lists the coordinates of a point that a snap may adjust. */
  enum class SnapAxes : unsigned char {

    /** Neither coordinate. */
    NONE,

    /** The x coordinate, as when dragging a left or right edge. */
    HORIZONTAL,

    /** The y coordinate, as when dragging a top or bottom edge. */
    VERTICAL,

    /** Both coordinates. */
    BOTH
  };

  /** Lists the sides of a box along one direction that a snap may move. */
  enum class SnapSide : unsigned char {

    /** Neither side. */
    NONE,

    /** The left or top side, as when the box is dragged out that way. */
    START,

    /** The right or bottom side. */
    END,

    /** Either side, the box keeping its center. */
    CENTER
  };

  /** The ends of a line in document space. */
  struct LineEnds {

    /** The start. */
    Point m_start = Point(0, 0);

    /** The end. */
    Point m_end = Point(0, 0);

    bool operator ==(const LineEnds&) const = default;
  };

  /**
   * Adjusts what tools drag so that it lines up with the rest of the
   * document, as smart guides do, and shows the distances between nodes.
   * The base class snaps and shows nothing, rounding a move's displacement
   * to whole units.
   */
  class SnapService {
    public:
      virtual ~SnapService() = default;

      /**
       * Begins a gesture dragging nodes or drawing one.
       * @param container The container whose children and frame are
       *        snapped to, or nil for the canvas.
       * @param nodes The nodes dragged, which are not snapped to.
       */
      virtual void begin(
        const NodeId& container, const std::vector<NodeId>& nodes);

      /**
       * Begins a gesture dragging what fills a node, which snaps only to
       * that node and is not rounded to whole units.
       * @param node The node.
       */
      virtual void begin_within(const NodeId& node);

      /**
       * Adds nodes that the gesture begun most recently snaps to, though
       * they lie within a node it drags.
       * @param nodes The nodes.
       */
      virtual void include(const std::vector<NodeId>& nodes);

      /**
       * Adjusts the displacement of a selection being moved, rounded to
       * whole units as Adobe XD does.
       * @param bounds The selection's bounds in document space before the
       *        move.
       * @param delta The displacement proposed, in document units, zero
       *        across the direction Shift constrains a move to.
       * @param modifiers The modifier keys held.
       * @return The displacement to apply.
       */
      virtual Point snap_move(
        const Rect& bounds, Point delta, Qt::KeyboardModifiers modifiers);

      /**
       * Adjusts a point that a resize drags an edge or corner to, or that a
       * drawing tool draws from or to.
       * @param point The point proposed, in document space.
       * @param axes The coordinates that may be adjusted.
       * @param modifiers The modifier keys held.
       * @return The point to use.
       */
      virtual Point snap_point(
        Point point, SnapAxes axes, Qt::KeyboardModifiers modifiers);

      /**
       * Adjusts the ends of a line being drawn or reshaped, as Adobe XD
       * snaps them: the end snaps, or the start instead when the line is
       * mirrored about its center and the start lies nearer what it snaps
       * to, sliding along the line when its angle is kept, and a mirrored
       * line's other end moves the opposite way.
       * @param start The end that stays put unless the line is mirrored, in
       *        document space.
       * @param end The end dragged, in document space.
       * @param is_angle_kept Whether the line keeps its angle.
       * @param is_mirrored Whether the ends move about the line's center.
       * @param modifiers The modifier keys held.
       * @return The ends to use.
       */
      virtual LineEnds snap_line(Point start, Point end, bool is_angle_kept,
        bool is_mirrored, Qt::KeyboardModifiers modifiers);

      /**
       * Adjusts a box being drawn or resized from its center or keeping its
       * aspect, as Adobe XD snaps its sides: the side nearer what it snaps
       * to along each direction, or along only the nearer direction when
       * the aspect is kept, the box keeping its aspect and center.
       * @param box The box proposed, in document space.
       * @param horizontal The sides that may snap horizontally.
       * @param vertical The sides that may snap vertically.
       * @param aspect The aspect kept, if any.
       * @param modifiers The modifier keys held.
       * @return The box to use.
       */
      virtual Rect snap_box(const Rect& box, SnapSide horizontal,
        SnapSide vertical, const std::optional<Size>& aspect,
        Qt::KeyboardModifiers modifiers);

      /**
       * Gives the bounds of what the point snap_point adjusted most recently
       * resized or drew, so that the guides drawn measure from them.
       * @param bounds The bounds in document space.
       */
      virtual void place(const Rect& bounds);

      /**
       * Shows the guides for what a box that is not dragged lines up with,
       * as after an arrow key moved it.
       * @param bounds The box in document space.
       */
      virtual void show_alignment(const Rect& bounds);

      /**
       * Returns <code>true</code> iff the point snap_point adjusted most
       * recently snapped to an artboard's layout or square grid along
       * either axis.
       */
      virtual bool is_grid_snapped() const;

      /** Ends the gesture begun most recently. */
      virtual void end();

      /**
       * Shows the distances between the selection and a node, as while Alt
       * is held over the node.
       * @param selection The selection's bounds in document space, or
       *        <code>std::nullopt</code> to stop showing distances.
       * @param target The bounds of the node in document space.
       * @param outlines The bounds in document space to outline.
       */
      virtual void measure(const std::optional<Rect>& selection,
        const Rect& target, const std::vector<Rect>& outlines = {});

      /**
       * Draws the guides showing what the most recent adjustment lined up
       * with, and the distances measured.
       * @param view The transform from document space to the overlay's
       *        logical units.
       * @param overlay The overlay to draw into.
       */
      virtual void draw(const Matrix& view, CanvasOverlay& overlay) const;
  };

  inline void SnapService::begin(
    const NodeId& container, const std::vector<NodeId>& nodes) {}

  inline void SnapService::begin_within(const NodeId& node) {}

  inline void SnapService::include(const std::vector<NodeId>& nodes) {}

  inline Point SnapService::snap_move(
      const Rect& bounds, Point delta, Qt::KeyboardModifiers modifiers) {
    return Point(std::floor(delta.m_x + 0.5), std::floor(delta.m_y + 0.5));
  }

  inline Point SnapService::snap_point(
      Point point, SnapAxes axes, Qt::KeyboardModifiers modifiers) {
    return point;
  }

  inline LineEnds SnapService::snap_line(Point start, Point end,
      bool is_angle_kept, bool is_mirrored, Qt::KeyboardModifiers modifiers) {
    return LineEnds(start, end);
  }

  inline Rect SnapService::snap_box(const Rect& box, SnapSide horizontal,
      SnapSide vertical, const std::optional<Size>& aspect,
      Qt::KeyboardModifiers modifiers) {
    return box;
  }

  inline void SnapService::place(const Rect& bounds) {}

  inline void SnapService::show_alignment(const Rect& bounds) {}

  inline bool SnapService::is_grid_snapped() const {
    return false;
  }

  inline void SnapService::end() {}

  inline void SnapService::measure(const std::optional<Rect>& selection,
    const Rect& target, const std::vector<Rect>& outlines) {}

  inline void SnapService::draw(
    const Matrix& view, CanvasOverlay& overlay) const {}
}

#endif
