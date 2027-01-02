#ifndef RELLU_TOOLS_SELECTION_HANDLES_HPP
#define RELLU_TOOLS_SELECTION_HANDLES_HPP
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/ResponsiveResize.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Geometry/Shapes.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Tools/SelectionBox.hpp"
#include "Rellu/Tools/Tool.hpp"

namespace Rellu {

  /**
   * Draws the selection and edits it through its handles as Adobe XD's
   * selection decorations do, whichever tool is active. The selection's
   * box resizes by the handles get_handle_layout shows, flipping what it
   * holds when dragged past the opposite side, and rotates from the rotate
   * handles beside them by whole degrees, in steps of 15 degrees while
   * Shift is held, giving the nodes the rotations RotationDrag tracks, a
   * repeat grid as Rotate Repeat Grid. A single
   * line shows a handle at each end instead, dragged to move that end,
   * constrained as constrain_drag does while Shift is held and about the
   * line's center while Alt is held, its ends snapping through the snap
   * service's snap_line. A single rectangle whose sides reach
   * RADIUS_HANDLE_SIDE also shows a corner radius handle inside each
   * corner, as far from both sides as the corner's radius, at least
   * RADIUS_HANDLE_INSET, hiding one of two handles within RADIUS_OVERLAP of
   * each other and a handle reaching a resize handle or the opposite side.
   * Dragging one rounds every corner alike, or only its own
   * corner while Alt is held, to the radius it showed plus the larger of
   * the drag's inward components, showing only that handle once it moves.
   * A single polygon shows a corner radius handle on its first corner's
   * bisector and a star ratio handle on the line from its center to the
   * middle of its first edge, as Adobe XD's polygon decoration places and
   * hides them, the star ratio handle only while the pointer is within the
   * polygon's bounds. Dragging the first sets every corner's radius, and
   * the second the star ratio, in steps of STAR_RATIO_STEP, or
   * STAR_RATIO_LARGE_STEP while Shift is held, snapping to the ratio
   * drawing a perfect star within STAR_RATIO_SNAP.
   * Dragging the top or bottom handle of auto
   * height text first makes it fixed size. Several nodes selected are
   * outlined each, and locked nodes are framed in grey, with small grey
   * handles that do nothing. A node locked itself, rather than through a
   * container, whose width or height reaches LOCK_BADGE_SIDE also shows a
   * round lock badge centered on its top left corner. Text in a fixed size
   * frame shows the frame's bottom edge dashed, or its top edge when the
   * text is flipped vertically, and rings the handle on that edge in red
   * around a red dot while its text overflows the frame. A repeat grid is
   * outlined in
   * dashed green and a scroll group dashes the edges along the direction
   * it scrolls. Once a drag resizing, rotating or moving the end of a line
   * moves, the selection is hidden until it ends, except that text in a
   * frame keeps its outline and a scroll group its outline and the handle
   * dragged. A component instance selected alone is outlined in green with
   * green handles and a diamond badge centered on its top left corner once
   * its width or height reaches COMPONENT_BADGE_SIDE: white edged in green,
   * with a green dot while the instance has overrides, or green edged in
   * white for a main component. Hidden nodes selected only are outlined,
   * in grey if locked, without handles. While a resize with Responsive
   * Resize moves, each child of a single unrotated node, or each of several
   * nodes, whose constraints apply shows a pink line from each pinned side
   * to the matching edge of the resized bounds, the opposite side once
   * the resize flips that way, and an outline if any
   * constraint is on, up to MAXIMUM_CONSTRAINED nodes. Each drag is one
   * undoable step.
   */
  class SelectionHandles {
    public:

      /** The radius in logical units of a corner radius handle. */
      static constexpr auto RADIUS_HANDLE_RADIUS = 4.0;

      /** The radius in logical units of a handle of a locked node. */
      static constexpr auto LOCKED_HANDLE_RADIUS = 2.33;

      /** The radius in logical units of the lock badge. */
      static constexpr auto LOCK_BADGE_RADIUS = 8.0;

      /**
       * The length in logical units the width or height of a locked node
       * must reach for its lock badge to show.
       */
      static constexpr auto LOCK_BADGE_SIDE = 20.0;

      /** The side in logical units of a component badge's diamond. */
      static constexpr auto BADGE_SIDE = 9.31;

      /** The radius in logical units of a component badge's dot. */
      static constexpr auto BADGE_DOT_RADIUS = 1.5;

      /**
       * The offset in logical units of a component badge's center from the
       * top left corner of the selection, along its sides.
       */
      static constexpr auto BADGE_OFFSET_X = 0.5;

      /**
       * The offset in logical units of a component badge's center from the
       * top left corner of the selection, down its sides.
       */
      static constexpr auto BADGE_OFFSET_Y = 0.38;

      /**
       * The length in logical units the width or height of a component
       * instance must reach for its badge to show.
       */
      static constexpr auto COMPONENT_BADGE_SIDE = 20.0;

      /** The most nodes whose constraints show while resizing. */
      static constexpr auto MAXIMUM_CONSTRAINED = std::size_t(80);

      /**
       * The smallest distance in logical units between a corner radius
       * handle and the sides meeting at its corner.
       */
      static constexpr auto RADIUS_HANDLE_INSET = 14.0;

      /**
       * The length in logical units both sides of a rectangle must reach
       * for its corner radius handles to show.
       */
      static constexpr auto RADIUS_HANDLE_SIDE = 2 * RADIUS_HANDLE_INSET;

      /**
       * The distance in logical units between two corner radius handles
       * within which one of them is hidden.
       */
      static constexpr auto RADIUS_OVERLAP = 6.0;

      /** The radius in logical units of a polygon's star ratio handle. */
      static constexpr auto STAR_RATIO_HANDLE_RADIUS = 4.5;

      /**
       * The distance in logical units from a polygon's first corner within
       * which its corner radius handle stays while the radius is small.
       */
      static constexpr auto POLYGON_RADIUS_INSET = 14 * 1.4142135623730951;

      /** The step a polygon's star ratio is dragged by. */
      static constexpr auto STAR_RATIO_STEP = 1.0;

      /** The step a polygon's star ratio is dragged by while Shift is held. */
      static constexpr auto STAR_RATIO_LARGE_STEP = 10.0;

      /**
       * The distance from the ratio drawing a perfect star within which a
       * dragged star ratio snaps to it.
       */
      static constexpr auto STAR_RATIO_SNAP = 4.0;

      /** The radius in logical units rounding a scroll group's handles. */
      static constexpr auto SCROLL_HANDLE_RADIUS = 3.0;

      /**
       * The distance in logical units along either axis a press on a handle
       * moves before it drags the handle.
       */
      static constexpr auto DRAG_THRESHOLD = 3.0;

      /** Constructs a SelectionHandles without a drag in progress. */
      SelectionHandles();

      /**
       * Returns the box framing the selection.
       * @param context The context worked in.
       */
      std::optional<SelectionBox> get_box(const ToolContext& context) const;

      /**
       * Highlights the handle under a position, as Adobe XD fills the
       * handle under the pointer, and returns the pointer to show there.
       * @param context The context worked in.
       * @param position The position in logical units.
       * @return The pointer, or <code>std::nullopt</code> if no handle is
       *         there.
       */
      std::optional<ToolCursor> hover(
        const ToolContext& context, Point position);

      /** Removes the highlight of the handle under the pointer. */
      void leave();

      /**
       * Starts dragging the handle under a press.
       * @param context The context worked in.
       * @param event The press.
       * @return <code>true</code> iff a drag started.
       */
      bool press(ToolContext& context, const PointerEvent& event);

      /**
       * Continues the drag.
       * @param context The context worked in.
       * @param event The pointer move.
       */
      void move(ToolContext& context, const PointerEvent& event);

      /**
       * Ends the drag.
       * @param context The context worked in.
       */
      void release(ToolContext& context);

      /**
       * Abandons the drag, reverting what it changed.
       * @param context The context worked in.
       */
      void cancel(ToolContext& context);

      /**
       * Fits text in a fixed size frame selected alone to its content when
       * the handle on the frame's dashed edge is double clicked, making it
       * Auto Height in a step labelled Resize unless it already fits.
       * @param context The context worked in.
       * @param position The position double clicked in logical units.
       * @return <code>true</code> iff the <i>position</i> lies on that
       *         handle.
       */
      bool fit_text(ToolContext& context, Point position);

      /**
       * Returns the locked node whose lock badge lies under a position.
       * @param context The context worked in.
       * @param position The position in logical units.
       * @return The node, or nil if no lock badge is there.
       */
      NodeId find_lock_badge(const ToolContext& context, Point position) const;

      /** Returns <code>true</code> iff a drag is in progress. */
      bool is_active() const;

      /**
       * Returns <code>true</code> iff a drag resizing, rotating or moving
       * the end of a line is in progress.
       */
      bool is_transforming() const;

      /**
       * Returns <code>true</code> iff a drag resizing has changed the
       * selection.
       */
      bool is_resizing() const;

      /** Returns the pointer to show during the drag. */
      ToolCursor get_cursor() const;

      /**
       * Draws the selection with its handles.
       * @param context The context worked in.
       * @param overlay The overlay to draw into.
       * @param has_radius_handles Whether the corner radius handles show.
       */
      void draw(const ToolContext& context, CanvasOverlay& overlay,
        bool has_radius_handles) const;

      /**
       * Draws the outline of a box framing the selection, without handles.
       * @param context The context worked in.
       * @param box The box.
       * @param overlay The overlay to draw into.
       */
      void draw_outline(const ToolContext& context, const SelectionBox& box,
        CanvasOverlay& overlay) const;

    private:
      enum class Gesture : unsigned char {
        NONE,
        RESIZE,
        ROTATE,
        RADIUS,
        ENDPOINT,
        POLYGON_RADIUS,
        STAR_RATIO
      };
      struct RadiusHandles {
        NodeId m_id;
        Rect m_rect;
        Matrix m_transform;
        CornerRadii m_radii;
        double m_limit;
        double m_minimum;
        std::array<Point, 4> m_points;
        std::array<bool, 4> m_is_shown;
        std::array<std::vector<std::size_t>, 4> m_overlaps;
      };
      struct PolygonHandles {
        NodeId m_id;
        Matrix m_transform;
        std::vector<Point> m_vertices;
        Point m_center;
        Point m_middle;
        int m_corner_count;
        double m_radius;
        double m_maximum;
        double m_ratio;
        double m_angle;
        Point m_radius_handle;
        Point m_star_handle;
        bool m_is_radius_shown;
        bool m_is_star_shown;
      };
      struct LineHandles {
        NodeId m_id;
        std::array<Point, 2> m_points;
      };
      struct Hover {
        Gesture m_gesture;
        std::size_t m_index;
      };
      struct Constrained {
        NodeId m_id;
        Constraints m_constraints;
        bool m_is_stack;
        std::optional<Orientation> m_cell;
      };
      Gesture m_gesture;
      std::optional<Point> m_hover;
      Point m_press_document;
      Point m_press_view;
      std::vector<NodeId> m_nodes;
      SelectionBox m_box;
      Handle m_handle;
      Point m_grab_offset;
      Rect m_resized;
      ResizeRule m_rule;
      std::shared_ptr<ResizeMemo> m_memo;
      double m_angle;
      double m_raw_angle;
      std::optional<RotationDrag> m_rotation_drag;
      bool m_is_applied;
      bool m_is_moved;
      std::optional<RadiusHandles> m_radius_handles;
      std::optional<PolygonHandles> m_polygon;
      std::size_t m_corner;
      double m_radius;
      std::optional<CornerRadii> m_radii;
      NodeId m_line;
      Matrix m_parent_transform;
      std::size_t m_endpoint;
      Point m_fixed;
      Point m_dragged;
      bool m_is_coordinate_snapped;
      std::optional<Handle> m_scroll_handle;
      bool m_is_scroll_drag;
      std::vector<Constrained> m_constrained;
      ToolCursor m_cursor;
      mutable std::optional<std::uint64_t> m_revision;
      mutable std::vector<NodeId> m_cached_nodes;
      mutable std::vector<NodeId> m_movable_nodes;
      mutable std::optional<SelectionBox> m_cached_box;
      mutable bool m_is_overflowing;
      mutable std::vector<SelectionBox> m_cached_outlines;

      void update_cache(const ToolContext& context) const;
      const std::vector<NodeId>& get_movable(const ToolContext& context) const;
      void record_constraints(const ToolContext& context);
      void draw_constraints(
        const ToolContext& context, CanvasOverlay& overlay) const;
      bool is_locked_selection(const ToolContext& context) const;
      Hover find_hover(const ToolContext& context) const;
      NodeId find_badged(const ToolContext& context) const;
      HandleLayout get_layout(
        const ToolContext& context, const SelectionBox& box) const;
      std::optional<HandleHit> find_grab(
        const ToolContext& context, Point position) const;
      std::optional<RadiusHandles> get_radius_handles(
        const ToolContext& context) const;
      std::optional<std::size_t> find_radius_handle(
        const ToolContext& context, Point position) const;
      std::optional<PolygonHandles> get_polygon_handles(
        const ToolContext& context) const;
      std::optional<Gesture> find_polygon_handle(
        const ToolContext& context, Point position) const;
      void update_polygon(ToolContext& context, const PointerEvent& event);
      void draw_dragged_polygon(
        const ToolContext& context, CanvasOverlay& overlay) const;
      std::optional<LineHandles> get_line_handles(
        const ToolContext& context) const;
      std::optional<std::size_t> find_endpoint(
        const ToolContext& context, Point position) const;
      void begin_endpoint(ToolContext& context, const LineHandles& handles,
        std::size_t endpoint);
      void update_resize(ToolContext& context, const PointerEvent& event);
      Rect snap_sides(ToolContext& context, const Rect& rect,
        const std::optional<Size>& aspect, bool is_centered,
        Qt::KeyboardModifiers modifiers) const;
      void update_rotate(ToolContext& context, const PointerEvent& event);
      void update_radius(ToolContext& context, const PointerEvent& event);
      void update_endpoint(ToolContext& context, const PointerEvent& event);
      void finish(ToolContext& context);
      void draw_box(const ToolContext& context, const SelectionBox& box,
        CanvasOverlay& overlay, bool has_handles) const;
      void draw_locked(const ToolContext& context, const SelectionBox& box,
        CanvasOverlay& overlay) const;
      void draw_dragged_radius(
        const ToolContext& context, CanvasOverlay& overlay) const;
  };

  /**
   * Returns the top level nodes of the selection that are not locked, nor
   * inside a locked node.
   * @param context The context worked in.
   */
  std::vector<NodeId> get_movable_nodes(const ToolContext& context);

  /**
   * Adds the outline of a quadrilateral to an overlay.
   * @param overlay The overlay to draw into.
   * @param corners The corners in logical units, clockwise.
   * @param color The color.
   * @param dashes Whether each side, from a corner to the next, is dashed
   *        as Adobe XD dashes its decorations, two units on and two off
   *        from half a unit past the corner.
   * @param visible The area of the view in logical units outside which no
   *        dash is added, if any.
   */
  void add_box_outline(CanvasOverlay& overlay,
    const std::array<Point, 4>& corners, Color color,
    const std::array<bool, 4>& dashes = {},
    const std::optional<Rect>& visible = std::nullopt);

  /**
   * Returns the corners of the line along which Adobe XD centers a box's
   * one unit outline, OUTLINE_INSET inside its edges, or the box's center
   * along an axis where the box is narrower than a unit.
   * @param corners The box's corners in logical units, clockwise.
   */
  std::array<Point, 4> inset_outline(const std::array<Point, 4>& corners);

  /**
   * Adds a line to an overlay, dashed as Adobe XD dashes its decorations,
   * two units on and two off from half a unit past its start.
   * @param overlay The overlay to draw into.
   * @param start The start in logical units.
   * @param end The end in logical units.
   * @param color The color.
   * @param visible The area of the view in logical units outside which no
   *        dash is added, if any.
   */
  void add_dashed_line(CanvasOverlay& overlay, Point start, Point end,
    Color color, const std::optional<Rect>& visible = std::nullopt);

  /**
   * Adds a line to an overlay, dashed as Adobe XD dashes the viewport of a
   * scroll group edited inside: one unit wide and antialiased, two units on
   * and two off from its start.
   * @param overlay The overlay to draw into.
   * @param start The start in logical units.
   * @param end The end in logical units.
   * @param color The color.
   * @param visible The area of the view in logical units outside which no
   *        dash is added, if any.
   */
  void add_viewport_line(CanvasOverlay& overlay, Point start, Point end,
    Color color, const std::optional<Rect>& visible = std::nullopt);
}

#endif
