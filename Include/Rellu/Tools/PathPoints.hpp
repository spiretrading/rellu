#ifndef RELLU_TOOLS_PATH_POINTS_HPP
#define RELLU_TOOLS_PATH_POINTS_HPP
#include <compare>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "Rellu/Commands/PathCommands.hpp"
#include "Rellu/Geometry/Contour.hpp"
#include "Rellu/Geometry/Matrix.hpp"
#include "Rellu/Geometry/Point.hpp"
#include "Rellu/Geometry/Rect.hpp"
#include "Rellu/Model/NodeId.hpp"
#include "Rellu/Rendering/CanvasOverlay.hpp"
#include "Rellu/Tools/AnchorIndex.hpp"
#include "Rellu/Tools/ToolContext.hpp"

namespace Rellu {

  /** Lists the handles of an anchor. */
  enum class HandleSide : unsigned char {

    /** The handle of the segment arriving at the anchor. */
    IN,

    /** The handle of the segment leaving the anchor. */
    OUT
  };

  /** Identifies a handle of an anchor. */
  struct HandleIndex {

    /** The anchor. */
    AnchorIndex m_anchor;

    /** The side of the anchor the handle lies on. */
    HandleSide m_side;

    bool operator ==(const HandleIndex&) const = default;
  };

  /** A point on a segment of a path. */
  struct SegmentPosition {

    /** The index of the contour. */
    std::size_t m_contour;

    /** The position on the contour. */
    ContourPosition m_position;
  };

  /** The points of a shape node as its outline is edited. */
  struct EditablePath {

    /** The node. */
    NodeId m_node;

    /** The contours in the node's local space. */
    std::vector<Contour> m_contours;

    /** The fill rule of the outline. */
    FillRule m_fill_rule = FillRule::NON_ZERO;

    /** The transform from the node's local space to document space. */
    Matrix m_transform;
  };

  /**
   * Tests whether the points of a node can be edited: a visible, unlocked
   * shape other than a compound shape, also one a component's copy shows.
   * @param document The document holding the node.
   * @param id The node's id.
   */
  bool is_point_editable(const Document& document, const NodeId& id);

  /**
   * Loads the points of a node.
   * @param document The document holding the node.
   * @param id The node's id.
   * @return The points, or <code>std::nullopt</code> if the node's points
   *         can not be edited.
   */
  std::optional<EditablePath> load_path(
    const Document& document, const NodeId& id);

  /**
   * Makes the command giving a node the outline of edited points.
   * @param label The label naming the operation.
   * @param path The edited points.
   */
  std::unique_ptr<SetPathCommand> make_path_command(
    std::string label, const EditablePath& path);

  /**
   * Opens the last contour of a closed path at its first point and centers
   * the node's stroke.
   * @param label The label naming the operation.
   * @param path The edited points, updated to the opened path.
   * @return The command giving the node the opened outline.
   */
  std::unique_ptr<Command> open_path(std::string label, EditablePath& path);

  /**
   * Returns the anchor at an index in document space.
   * @param path The points.
   * @param index The anchor's index.
   */
  Anchor get_anchor(const EditablePath& path, const AnchorIndex& index);

  /**
   * Finds the anchor nearest a point.
   * @param context The context worked in.
   * @param path The points to search.
   * @param position The point in logical units.
   * @param reach The distance in logical units within which an anchor is
   *        found.
   * @return The nearest anchor within the <i>reach</i>, if any.
   */
  std::optional<AnchorIndex> find_anchor(const ToolContext& context,
    const EditablePath& path, Point position, double reach);

  /**
   * Finds the handle of shown anchors nearest a point.
   * @param context The context worked in.
   * @param path The points to search.
   * @param anchors The anchors whose handles are shown.
   * @param position The point in logical units.
   * @param reach The distance in logical units within which a handle is
   *        found.
   * @return The nearest handle within the <i>reach</i>, if any.
   */
  std::optional<HandleIndex> find_handle(const ToolContext& context,
    const EditablePath& path, const std::vector<AnchorIndex>& anchors,
    Point position, double reach);

  /**
   * Finds the point of a path's segments nearest a point.
   * @param context The context worked in.
   * @param path The points to search.
   * @param position The point in logical units.
   * @param reach The distance in logical units within which a segment is
   *        found.
   * @return The nearest point within the <i>reach</i>, if any.
   */
  std::optional<SegmentPosition> find_segment(const ToolContext& context,
    const EditablePath& path, Point position, double reach);

  /**
   * Tests whether an anchor's handles mirror each other, pointing in
   * opposite directions at equal lengths.
   * @param anchor The anchor to test.
   */
  bool is_symmetric(const Anchor& anchor);

  /**
   * Moves a handle of an anchor.
   * @param anchor The anchor.
   * @param side The side of the handle moved.
   * @param point The handle's new position in the anchor's space.
   * @param is_linked Whether the opposite handle moves to mirror the moved
   *        one.
   */
  void move_handle(
    Anchor& anchor, HandleSide side, Point point, bool is_linked);

  /**
   * Constrains a displacement to the nearest multiple of 45 degrees,
   * keeping its length along that direction.
   * @param delta The displacement.
   */
  Point constrain_to_45_degrees(Point delta);

  /** The radius in logical units of an anchor as draw_path draws one. */
  constexpr auto PATH_ANCHOR_RADIUS = 4.0;

  /** The radius in logical units of a handle as draw_path draws one. */
  constexpr auto PATH_HANDLE_RADIUS = 3.0;

  /**
   * The distance in logical units along each axis within which a handle
   * lies on its anchor, neither drawn nor found.
   */
  constexpr auto PATH_HANDLE_SLOP = 3.0;

  /**
   * Draws the outline of a path.
   * @param path The path in logical units.
   * @param color The color of the line.
   * @param overlay The overlay to draw into.
   */
  void draw_path_outline(
    const Path& path, Color color, CanvasOverlay& overlay);

  /**
   * Draws a path's outline, its anchors and the handles of some of them.
   * @param context The context worked in.
   * @param path The points to draw.
   * @param selection The anchors drawn as selected.
   * @param handles The anchors whose handles are drawn.
   * @param hover The pointer's position in logical units, if over the
   *        canvas, the handle or else the anchor under it drawn as
   *        selected.
   * @param reach The distance in logical units within which the pointer is
   *        over an anchor or a handle.
   * @param selected_handle The handle selected on its own, drawn as selected
   *        rather than its anchor, if any.
   * @param overlay The overlay to draw into.
   */
  void draw_path(const ToolContext& context, const EditablePath& path,
    const std::vector<AnchorIndex>& selection,
    const std::vector<AnchorIndex>& handles,
    const std::optional<Point>& hover, double reach,
    const std::optional<HandleIndex>& selected_handle,
    CanvasOverlay& overlay);

  /**
   * Draws the point a click adds an anchor at.
   * @param point The point in logical units.
   * @param radius The radius in logical units, at least
   *        PATH_ANCHOR_RADIUS.
   * @param overlay The overlay to draw into.
   */
  void draw_new_anchor(Point point, double radius, CanvasOverlay& overlay);

  /**
   * Draws an anchor as draw_path draws one.
   * @param point The anchor's point in logical units.
   * @param is_selected Whether the anchor is drawn as selected.
   * @param overlay The overlay to draw into.
   */
  void draw_path_anchor(Point point, bool is_selected, CanvasOverlay& overlay);

  /**
   * Draws a line of the color paths are drawn with.
   * @param start The start of the line in logical units.
   * @param end The end of the line in logical units.
   * @param overlay The overlay to draw into.
   */
  void draw_path_line(Point start, Point end, CanvasOverlay& overlay);

  /**
   * Draws a cubic Bezier curve of the color paths are drawn with.
   * @param anchor The anchor the curve leaves, in logical units.
   * @param end The anchor the curve arrives at, in logical units.
   * @param overlay The overlay to draw into.
   */
  void draw_path_curve(
    const Anchor& anchor, const Anchor& end, CanvasOverlay& overlay);
}

#endif
