#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>
#include <variant>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/CornerRadiusCommands.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Locks.hpp"
#include "Rellu/Commands/PolygonCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/ScrollGroupCommands.hpp"
#include "Rellu/Commands/TextCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/ShapeGeometry.hpp"
#include "Rellu/Text/FontLibrary.hpp"
#include "Rellu/Text/TextLayout.hpp"
#include "Rellu/Tools/SelectionHandles.hpp"

using namespace Rellu;

namespace {
  constexpr auto SELECTION_COLOR = make_color(38, 128, 235);
  constexpr auto GRID_COLOR = make_color(30, 203, 64);
  constexpr auto OVERFLOW_COLOR = make_color(215, 55, 63);
  constexpr auto HANDLE_FILL = make_color(255, 255, 255);
  constexpr auto LOCKED_COLOR = make_color(162, 162, 162);
  constexpr auto CONSTRAINT_COLOR = make_color(255, 74, 225, 0.5);
  constexpr auto GRIP_COLOR = make_color(255, 255, 255);
  constexpr auto LINE_WIDTH = 1.0;
  constexpr auto DASH_LENGTH = 2.0;
  constexpr auto DASH_OFFSET = 0.5;
  constexpr auto FIT_TOLERANCE = 1e-6;
  constexpr auto RADIUS_STACKING =
    std::array<std::size_t, 4>({2, 3, 1, 0});
  constexpr auto RADIUS_DOT_RADIUS = 1.5;
  constexpr auto STAR_DOT_RADIUS = 1.5;
  constexpr auto STAR_STROKE_WIDTH = 1.5;
  constexpr auto POLYGON_EDGE_INSET = 6.0;
  constexpr auto HANDLE_OVERLAP = 2.0;
  constexpr auto SNAP_LINE_COLOR = make_color(32, 224, 255);
  constexpr auto FEWEST_SNAPPED_CORNERS = 5;
  constexpr auto MOST_SNAPPED_CORNERS = 20;
  constexpr auto SMALLEST_STAR_RATIO = 1.0;
  constexpr auto LARGEST_STAR_RATIO = 100.0;
  constexpr auto MINIMUM_SIZE = 1.0;
  constexpr auto MINIMUM_VIEWPORT = 2.0;
  constexpr auto MAXIMUM_OUTLINES = std::size_t(1000);
  constexpr auto GRIP_INSET = 5.4;
  constexpr auto GRIP_GAP = 3.0;
  constexpr auto DISTANT_ZOOM = 0.33;

  std::optional<std::pair<double, double>> get_dash_span(Point start,
      Point end, const std::optional<Rect>& visible, double phase) {
    auto length = distance(start, end);
    if(!visible) {
      return std::pair(phase, length);
    }
    auto margin = DASH_LENGTH + LINE_WIDTH;
    auto low = 0.0;
    auto high = 1.0;
    auto delta = end - start;
    auto clip = [&] (double p, double q) {
      if(p == 0) {
        return q >= 0;
      }
      auto ratio = q / p;
      if(p < 0) {
        if(ratio > high) {
          return false;
        }
        low = std::max(low, ratio);
      } else {
        if(ratio < low) {
          return false;
        }
        high = std::min(high, ratio);
      }
      return true;
    };
    if(!clip(-delta.m_x, start.m_x - visible->get_left() + margin) ||
        !clip(delta.m_x, visible->get_right() + margin - start.m_x) ||
        !clip(-delta.m_y, start.m_y - visible->get_top() + margin) ||
        !clip(delta.m_y, visible->get_bottom() + margin - start.m_y)) {
      return std::nullopt;
    }
    auto period = 2 * DASH_LENGTH;
    auto first = phase +
      std::floor(std::max(low * length - phase, 0.0) / period) * period;
    return std::pair(first, high * length);
  }

  struct Frame {
    Point m_origin;
    Point m_across;
    Point m_down;
    Size m_size;
  };

  bool is_shift(Qt::KeyboardModifiers modifiers) {
    return modifiers.testFlag(Qt::ShiftModifier);
  }

  bool is_alt(Qt::KeyboardModifiers modifiers) {
    return modifiers.testFlag(Qt::AltModifier);
  }

  bool is_artboard(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    return node && node->get_artboard();
  }

  bool is_hidden_selection(const ToolContext& context) {
    auto& document = context.get_document();
    auto& nodes = context.get_editor().get_selection().get_nodes();
    return !nodes.empty() && std::all_of(nodes.begin(), nodes.end(),
      [&] (const auto& id) {
        auto node = document.find(id);
        return node && !node->m_header.m_is_visible;
      });
  }

  const ComponentInstance* find_selected_instance(const ToolContext& context) {
    auto& nodes = context.get_editor().get_selection().get_nodes();
    if(nodes.size() != 1) {
      return nullptr;
    }
    auto node = context.get_document().find(nodes.front());
    return node ? get_instance_role(*node) : nullptr;
  }

  bool has_any_pin(const Constraints& constraints) {
    return constraints.m_left || constraints.m_right || constraints.m_top ||
      constraints.m_bottom || constraints.m_width || constraints.m_height;
  }

  std::optional<Orientation> get_cell_orientation(
      const Document& document, const NodeId& id) {
    auto node = document.find(id);
    auto parent = node && !node->m_parent.is_nil() ?
      document.find(node->m_parent) : nullptr;
    auto group = parent ? parent->get_group() : nullptr;
    if(!group || !group->m_stack || (group->m_stack->m_has_background &&
        parent->m_children.front() == id)) {
      return std::nullopt;
    }
    return group->m_stack->m_orientation;
  }

  void add_component_badge(CanvasOverlay& overlay, Point corner, double angle,
      bool is_main, bool has_overrides) {
    auto offset = Point(SelectionHandles::BADGE_OFFSET_X,
      SelectionHandles::BADGE_OFFSET_Y);
    auto turned = Point(offset.m_x * std::cos(angle) -
      offset.m_y * std::sin(angle),
      offset.m_x * std::sin(angle) + offset.m_y * std::cos(angle));
    auto diamond = OverlayShape();
    diamond.m_center = corner + turned;
    diamond.m_size = Size(SelectionHandles::BADGE_SIDE,
      SelectionHandles::BADGE_SIDE);
    diamond.m_angle = angle + std::numbers::pi / 4;
    diamond.m_is_snapped = false;
    if(is_main) {
      diamond.m_fill = GRID_COLOR;
      diamond.m_stroke = HANDLE_FILL;
      diamond.m_stroke_width = 1;
    } else {
      diamond.m_fill = HANDLE_FILL;
      diamond.m_stroke = GRID_COLOR;
      diamond.m_stroke_width = 1.5;
    }
    overlay.m_shapes.push_back(diamond);
    if(has_overrides && !is_main) {
      auto dot = OverlayShape();
      dot.m_center = diamond.m_center;
      dot.m_size = Size(2 * SelectionHandles::BADGE_DOT_RADIUS,
        2 * SelectionHandles::BADGE_DOT_RADIUS);
      dot.m_radius = SelectionHandles::BADGE_DOT_RADIUS;
      dot.m_fill = GRID_COLOR;
      dot.m_is_snapped = false;
      overlay.m_shapes.push_back(dot);
    }
  }

  const Node* find_displayed(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    if(!node || !node->get_reference()) {
      return node;
    }
    auto resolution = resolve_reference(document.get_nodes(), id);
    return resolution ? document.find(resolution->m_source) : nullptr;
  }

  const NodeHeader& get_displayed_header(
      const Document& document, const NodeId& id) {
    if(auto header = find_rendered_header(document, id)) {
      return *header;
    }
    return document.get(id).m_header;
  }

  bool is_responsive(
      const Document& document, const std::vector<NodeId>& nodes) {
    if(std::none_of(nodes.begin(), nodes.end(), [&] (const auto& id) {
        return get_displayed_header(document, id).m_constraints.m_is_enabled;
      })) {
      return false;
    } else if(nodes.size() != 1) {
      return true;
    }
    auto displayed = find_displayed(document, nodes.front());
    auto& node = displayed ? *displayed : document.get(nodes.front());
    if(node.get_artboard()) {
      return true;
    } else if(auto shape = node.get_shape()) {
      return std::holds_alternative<CompoundShape>(shape->m_geometry);
    } else if(auto group = node.get_group(); group && !group->m_repeat_grid) {
      return true;
    }
    return !find_instance(document, nodes.front()).is_nil();
  }

  double normalize(double angle) {
    while(angle > std::numbers::pi) {
      angle -= 2 * std::numbers::pi;
    }
    while(angle <= -std::numbers::pi) {
      angle += 2 * std::numbers::pi;
    }
    return angle;
  }

  std::array<Point, 4> to_view(
      const Matrix& view, const std::array<Point, 4>& corners) {
    return std::array<Point, 4>({view.map(corners[0]), view.map(corners[1]),
      view.map(corners[2]), view.map(corners[3])});
  }

  Size get_size(const std::array<Point, 4>& corners) {
    return Size(
      distance(corners[0], corners[1]), distance(corners[1], corners[2]));
  }

  Frame get_frame(const std::array<Point, 4>& corners) {
    auto across = corners[1] - corners[0];
    auto down = corners[3] - corners[0];
    auto size = Size(length(across), length(down));
    if(size.m_width > 0) {
      across = across / size.m_width;
    }
    if(size.m_height > 0) {
      down = down / size.m_height;
    }
    if(size.m_width == 0 && size.m_height == 0) {
      across = Point(1, 0);
      down = Point(0, 1);
    } else if(size.m_width == 0) {
      across = Point(down.m_y, -down.m_x);
    } else if(size.m_height == 0) {
      down = Point(-across.m_y, across.m_x);
    }
    return Frame(corners[0], across, down, size);
  }

  Point to_frame(const Frame& frame, Point point) {
    auto offset = point - frame.m_origin;
    return Point(dot(offset, frame.m_across), dot(offset, frame.m_down));
  }

  Point from_frame(const Frame& frame, Point point) {
    return frame.m_origin + frame.m_across * point.m_x +
      frame.m_down * point.m_y;
  }

  bool is_point_text(const Document& document, const NodeId& id) {
    auto node = find_displayed(document, id);
    auto text = node ? node->get_text() : nullptr;
    return text && std::holds_alternative<PositionedFrame>(text->m_frame);
  }

  bool is_auto_height_text(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    auto text = node ? node->get_text() : nullptr;
    return text && std::holds_alternative<AutoHeightFrame>(text->m_frame);
  }

  bool is_area_text(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    auto text = node ? node->get_text() : nullptr;
    return text && std::holds_alternative<AreaFrame>(text->m_frame);
  }

  bool is_text_frame(const Document& document, const NodeId& id) {
    return is_area_text(document, id) || is_auto_height_text(document, id);
  }

  std::optional<double> get_excess(const Document& document,
      const NodeId& id, const TextMeasurer& measurer) {
    auto node = document.find(id);
    auto text = node ? node->get_text() : nullptr;
    auto area = text ? std::get_if<AreaFrame>(&text->m_frame) : nullptr;
    if(!area) {
      return std::nullopt;
    }
    auto payload = *text;
    payload.m_frame = AutoHeightFrame(area->m_size.m_width);
    payload.m_layout = std::nullopt;
    return measurer(payload).m_height - area->m_size.m_height;
  }

  bool has_hidden_lines(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    auto text = node ? node->get_text() : nullptr;
    return text && is_overflowing(*text, get_default_font_library());
  }

  Handle get_adjust_handle(const Document& document, const NodeId& id) {
    if(document.get(id).get_text()->m_is_flipped_vertically) {
      return Handle::TOP;
    }
    return Handle::BOTTOM;
  }

  Point get_view_point(
      const ToolContext& context, const SelectionBox& box, Handle handle) {
    return context.to_view(box.m_transform.map(box.get_point(handle)));
  }

  Point get_handle_center(
      const ToolContext& context, const SelectionBox& box, Handle handle) {
    auto frame = get_frame(to_view(context.get_view(), box.get_corners()));
    auto offset = get_handle_offset(handle);
    return get_view_point(context, box, handle) +
      frame.m_across * offset.m_x + frame.m_down * offset.m_y;
  }

  Point snap_radius_handle(const Frame& frame, Point point,
      std::size_t corner) {
    auto local = to_frame(frame, point);
    auto radius = SelectionHandles::RADIUS_HANDLE_RADIUS;
    auto snap = [&] (double value, bool is_far) {
      if(is_far) {
        return std::floor(value - radius) + OUTLINE_INSET + radius;
      }
      return std::ceil(value - radius) - OUTLINE_INSET + radius;
    };
    return from_frame(frame, Point(snap(local.m_x, corner == 1 || corner == 2),
      snap(local.m_y, corner == 2 || corner == 3)));
  }

  double get_angle(Point from, Point to) {
    return std::atan2(to.m_y - from.m_y, to.m_x - from.m_x);
  }

  Point get_direction(Handle handle) {
    auto x = 0.0;
    if(handle == Handle::TOP_LEFT || handle == Handle::LEFT ||
        handle == Handle::BOTTOM_LEFT) {
      x = -1;
    } else if(handle == Handle::TOP_RIGHT || handle == Handle::RIGHT ||
        handle == Handle::BOTTOM_RIGHT) {
      x = 1;
    }
    auto y = 0.0;
    if(handle == Handle::TOP_LEFT || handle == Handle::TOP ||
        handle == Handle::TOP_RIGHT) {
      y = -1;
    } else if(handle == Handle::BOTTOM_LEFT || handle == Handle::BOTTOM ||
        handle == Handle::BOTTOM_RIGHT) {
      y = 1;
    }
    return Point(x, y);
  }

  double get_handle_angle(
      const ToolContext& context, const SelectionBox& box, Handle handle) {
    auto center = box.m_rect.get_center();
    return get_angle(context.to_view(box.m_transform.map(center)),
      context.to_view(box.m_transform.map(center + get_direction(handle))));
  }

  double get_corner_radius(const CornerRadii& radii, std::size_t corner) {
    if(corner == 0) {
      return radii.m_top_left;
    } else if(corner == 1) {
      return radii.m_top_right;
    } else if(corner == 2) {
      return radii.m_bottom_right;
    }
    return radii.m_bottom_left;
  }

  void set_corner_radius(
      CornerRadii& radii, std::size_t corner, double radius) {
    if(corner == 0) {
      radii.m_top_left = radius;
    } else if(corner == 1) {
      radii.m_top_right = radius;
    } else if(corner == 2) {
      radii.m_bottom_right = radius;
    } else {
      radii.m_bottom_left = radius;
    }
  }

  double get_corner_limit(
      const Rect& rect, const CornerRadii& radii, std::size_t corner) {
    auto fit = [] (double length, double radius) {
      return std::max(0.0, length - radius);
    };
    if(corner == 0) {
      return std::min(fit(rect.m_width, radii.m_top_right),
        fit(rect.m_height, radii.m_bottom_left));
    } else if(corner == 1) {
      return std::min(fit(rect.m_width, radii.m_top_left),
        fit(rect.m_height, radii.m_bottom_right));
    } else if(corner == 2) {
      return std::min(fit(rect.m_width, radii.m_bottom_left),
        fit(rect.m_height, radii.m_top_right));
    }
    return std::min(fit(rect.m_width, radii.m_bottom_right),
      fit(rect.m_height, radii.m_top_left));
  }

  Point get_corner_point(const Rect& rect, std::size_t corner) {
    if(corner == 0) {
      return rect.get_top_left();
    } else if(corner == 1) {
      return Point(rect.get_right(), rect.get_top());
    } else if(corner == 2) {
      return rect.get_bottom_right();
    }
    return Point(rect.get_left(), rect.get_bottom());
  }

  Point get_inward(std::size_t corner) {
    if(corner == 0) {
      return Point(1, 1);
    } else if(corner == 1) {
      return Point(-1, 1);
    } else if(corner == 2) {
      return Point(-1, -1);
    }
    return Point(1, -1);
  }

  NodeId get_container(
      const Document& document, const std::vector<NodeId>& nodes) {
    if(nodes.empty()) {
      return NodeId();
    }
    if(auto node = document.find(nodes.front())) {
      return node->m_parent;
    }
    return NodeId();
  }

  SnapAxes get_snap_axes(Handle handle) {
    if(is_corner(handle)) {
      return SnapAxes::BOTH;
    } else if(handle == Handle::LEFT || handle == Handle::RIGHT) {
      return SnapAxes::HORIZONTAL;
    }
    return SnapAxes::VERTICAL;
  }

  bool is_half_pixel_aligned(const Shape& shape) {
    auto& stroke = shape.m_style.m_stroke;
    return stroke && stroke->m_is_enabled &&
      stroke->m_alignment == StrokeAlignment::CENTER &&
      !(stroke->m_color == Color(0, 0, 0, 0));
  }

  Point snap_to_pixels(Point point, bool is_half_pixel) {
    if(is_half_pixel) {
      return Point(std::floor(point.m_x) + 0.5, std::floor(point.m_y) + 0.5);
    }
    return Point(std::round(point.m_x), std::round(point.m_y));
  }

  void add_handle(CanvasOverlay& overlay, Point center, double radius,
      Color fill, Color stroke) {
    auto shape = OverlayShape();
    shape.m_center = center;
    shape.m_size = Size(2 * radius, 2 * radius);
    shape.m_radius = radius;
    shape.m_fill = fill;
    if(!(stroke == Color(0, 0, 0, 0))) {
      shape.m_stroke = stroke;
      shape.m_stroke_width = LINE_WIDTH;
    }
    overlay.m_shapes.push_back(shape);
  }

  void add_scroll_handle(CanvasOverlay& overlay, const Frame& frame,
      Handle handle, double zoom) {
    auto rect = get_scroll_handle_rect(handle, frame.m_size, zoom);
    auto shape = OverlayShape();
    shape.m_center = from_frame(frame, rect.get_center());
    shape.m_size = rect.get_size();
    shape.m_angle = std::atan2(frame.m_across.m_y, frame.m_across.m_x);
    shape.m_radius = SelectionHandles::SCROLL_HANDLE_RADIUS;
    shape.m_fill = SELECTION_COLOR;
    overlay.m_shapes.push_back(shape);
    if(zoom < DISTANT_ZOOM) {
      return;
    }
    auto center = rect.get_center();
    auto is_vertical = handle == Handle::LEFT || handle == Handle::RIGHT;
    for(auto side : {-1.0, 1.0}) {
      auto offset = side * GRIP_GAP / 2;
      auto start = Point(rect.get_left() + GRIP_INSET, center.m_y + offset);
      auto end = Point(rect.get_right() - GRIP_INSET, center.m_y + offset);
      if(is_vertical) {
        start = Point(center.m_x + offset, rect.get_top() + GRIP_INSET);
        end = Point(center.m_x + offset, rect.get_bottom() - GRIP_INSET);
      }
      overlay.m_shapes.push_back(make_overlay_line(from_frame(frame, start),
        from_frame(frame, end), LINE_WIDTH, GRIP_COLOR));
    }
  }

  void add_radius_handle(
      CanvasOverlay& overlay, Point center, bool is_highlighted) {
    auto fill = HANDLE_FILL;
    auto dot = SELECTION_COLOR;
    if(is_highlighted) {
      std::swap(fill, dot);
    }
    add_handle(overlay, center, HandleLayout::HANDLE_OUTER_RADIUS, fill,
      SELECTION_COLOR);
    add_handle(overlay, center, RADIUS_DOT_RADIUS, dot, Color(0, 0, 0, 0));
  }

  void add_star_handle(
      CanvasOverlay& overlay, Point center, bool is_highlighted) {
    auto shape = OverlayShape();
    shape.m_center = center;
    auto radius = SelectionHandles::STAR_RATIO_HANDLE_RADIUS;
    shape.m_size = Size(2 * radius, 2 * radius);
    shape.m_radius = radius;
    shape.m_fill = SELECTION_COLOR;
    shape.m_stroke = HANDLE_FILL;
    shape.m_stroke_width = STAR_STROKE_WIDTH;
    overlay.m_shapes.push_back(shape);
    add_handle(overlay, center, STAR_DOT_RADIUS,
      is_highlighted ? SELECTION_COLOR : HANDLE_FILL, Color(0, 0, 0, 0));
  }

  double get_angle_at(Point previous, Point vertex, Point next) {
    auto before = previous - vertex;
    auto after = next - vertex;
    if(length(before) == 0 || length(after) == 0) {
      return 0;
    }
    return std::atan2(std::abs(cross(before, after)), dot(before, after));
  }

  double get_maximum_polygon_radius(const std::vector<Point>& vertices) {
    auto count = vertices.size();
    auto distances = std::vector<double>(count, 0);
    for(auto i = std::size_t(0); i != count; ++i) {
      auto half_tangent = std::tan(get_angle_at(vertices[(i + count - 1) %
        count], vertices[i], vertices[(i + 1) % count]) / 2);
      if(half_tangent > 0) {
        distances[i] = 1 / half_tangent;
      }
    }
    auto maximum = std::numeric_limits<double>::infinity();
    for(auto i = std::size_t(0); i != count; ++i) {
      auto next = (i + 1) % count;
      auto needed = distances[i] + distances[next];
      if(needed > 0) {
        maximum = std::min(
          maximum, distance(vertices[i], vertices[next]) / needed);
      }
    }
    if(!std::isfinite(maximum)) {
      return 0;
    }
    return maximum;
  }

  double get_line_distance(Point point, Point start, Point end) {
    auto direction = end - start;
    auto extent = length(direction);
    if(extent == 0) {
      return distance(point, start);
    }
    return std::abs(cross(direction, point - start)) / extent;
  }

  std::optional<double> get_star_snap(int corner_count) {
    if(corner_count < FEWEST_SNAPPED_CORNERS ||
        corner_count > MOST_SNAPPED_CORNERS) {
      return std::nullopt;
    }
    auto start = -std::numbers::pi / 2;
    if(corner_count % 2 == 0) {
      start += std::numbers::pi / corner_count;
    }
    auto get_corner = [&] (int index) {
      auto angle = start + 2 * std::numbers::pi * index / corner_count;
      return Point(std::cos(angle), std::sin(angle));
    };
    auto first = get_corner(0);
    auto second = get_corner(1);
    auto third = get_corner(2);
    auto outer = cross(third, first);
    auto inner = cross(third, second);
    return 100 * 2 * std::abs(outer) / std::abs(2 * inner + outer);
  }

  struct RadiusPlacement {
    double m_reach;
    double m_radius;
  };

  RadiusPlacement place_polygon_radius(
      double radius, double maximum, double angle, double zoom) {
    auto half = std::sin(angle / 2);
    auto handle_radius = SelectionHandles::RADIUS_HANDLE_RADIUS / zoom;
    auto inset = SelectionHandles::POLYGON_RADIUS_INSET / zoom;
    auto edge = POLYGON_EDGE_INSET / zoom;
    auto reach = half != 0 ? radius / half : 0.0;
    if(reach > inset && radius > handle_radius) {
      return RadiusPlacement(reach, radius);
    } else if(reach <= inset && inset * half > handle_radius) {
      return RadiusPlacement(inset, inset * half);
    }
    auto edge_reach = half != 0 ? edge / half : 0.0;
    auto maximum_reach = half != 0 ? maximum / half : 0.0;
    if(edge_reach > maximum_reach) {
      return RadiusPlacement(maximum_reach, maximum);
    }
    return RadiusPlacement(edge_reach, edge);
  }

  void add_lock_badge(CanvasOverlay& overlay, Point center) {
    auto radius = SelectionHandles::LOCK_BADGE_RADIUS;
    auto origin = center - Point(radius, radius);
    auto add = [&] (const Rect& rect, double corner, Color fill,
        Color stroke) {
      auto shape = OverlayShape();
      shape.m_center = origin + rect.get_center();
      shape.m_size = rect.get_size();
      shape.m_radius = corner;
      shape.m_fill = fill;
      if(!(stroke == Color(0, 0, 0, 0))) {
        shape.m_stroke = stroke;
        shape.m_stroke_width = LINE_WIDTH;
      }
      overlay.m_shapes.push_back(shape);
    };
    add(Rect(0, 0, 2 * radius, 2 * radius), radius, LOCKED_COLOR,
      HANDLE_FILL);
    add(Rect(6, 4.5, 4, 5), 2, Color(0, 0, 0, 0), HANDLE_FILL);
    add(Rect(4.5, 7.5, 7, 5), 1, HANDLE_FILL, Color(0, 0, 0, 0));
  }
}

SelectionHandles::SelectionHandles()
  : m_gesture(Gesture::NONE),
    m_press_document(0, 0),
    m_press_view(0, 0),
    m_handle(Handle::TOP_LEFT),
    m_grab_offset(0, 0),
    m_resized(0, 0, 0, 0),
    m_rule(ResizeRule::RESPONSIVE),
    m_angle(0),
    m_raw_angle(0),
    m_is_applied(false),
    m_is_moved(false),
    m_corner(0),
    m_radius(0),
    m_endpoint(0),
    m_fixed(0, 0),
    m_dragged(0, 0),
    m_is_coordinate_snapped(false),
    m_is_scroll_drag(false),
    m_is_overflowing(false) {}

std::optional<SelectionBox> SelectionHandles::get_box(
    const ToolContext& context) const {
  update_cache(context);
  return m_cached_box;
}

std::optional<ToolCursor> SelectionHandles::hover(
    const ToolContext& context, Point position) {
  m_hover = position;
  if(is_hidden_selection(context)) {
    return std::nullopt;
  }
  if(find_endpoint(context, position)) {
    return ToolCursor();
  } else if(auto grab = find_grab(context, position)) {
    auto angle = get_handle_angle(context, *get_box(context), grab->m_handle);
    if(grab->m_action == HandleAction::RESIZE) {
      return ToolCursor(CursorKind::RESIZE, angle);
    }
    return ToolCursor(CursorKind::ROTATE, angle);
  } else if(find_radius_handle(context, position)) {
    return ToolCursor();
  } else if(auto gesture = find_polygon_handle(context, position)) {
    if(*gesture == Gesture::STAR_RATIO) {
      return ToolCursor(CursorKind::STAR_RATIO);
    }
    return ToolCursor();
  }
  return std::nullopt;
}

void SelectionHandles::leave() {
  m_hover = std::nullopt;
}

bool SelectionHandles::press(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton) {
    return false;
  }
  if(m_gesture != Gesture::NONE) {
    finish(context);
  }
  auto& editor = context.get_editor();
  auto& document = context.get_document();
  auto position = event.m_position;
  m_press_document = context.to_document(position);
  m_press_view = position;
  m_is_applied = false;
  m_is_moved = false;
  m_constrained.clear();
  if(is_hidden_selection(context)) {
    return false;
  }
  if(auto endpoint = find_endpoint(context, position)) {
    begin_endpoint(context, *get_line_handles(context), *endpoint);
    return true;
  }
  if(auto grab = find_grab(context, position)) {
    m_cursor = *hover(context, position);
    m_nodes = get_movable(context);
    m_box = *get_box(context);
    m_handle = grab->m_handle;
    m_is_scroll_drag =
      get_layout(context, m_box).m_style == HandleStyle::SCROLL_GROUP;
    if(m_is_scroll_drag) {
      m_scroll_handle = m_handle;
    }
    if(grab->m_action == HandleAction::RESIZE) {
      m_gesture = Gesture::RESIZE;
      m_resized = m_box.m_rect;
      m_rule = ResizeRule::RESPONSIVE;
      m_memo = std::make_shared<ResizeMemo>();
      record_constraints(context);
      m_grab_offset = Point(0, 0);
      if(auto inverse = invert(m_box.m_transform)) {
        m_grab_offset =
          m_box.get_point(m_handle) - inverse->map(m_press_document);
      }
    } else {
      m_gesture = Gesture::ROTATE;
      m_angle = 0;
      m_raw_angle = 0;
      auto rotations = std::vector<double>();
      auto angles = std::vector<double>();
      for(auto& id : m_nodes) {
        auto transform = get_transform(document, id);
        rotations.push_back(
          fit_rotation(document.get(id).m_header.m_rotation, transform));
        angles.push_back(get_rotation(transform));
      }
      m_rotation_drag.emplace(std::move(rotations), std::move(angles));
    }
    editor.get_history().seal();
    context.get_snap_service().begin(
      get_container(document, m_nodes), m_nodes);
    if(m_is_scroll_drag) {
      auto content = document.get(m_nodes.front()).m_children;
      for(auto& child : document.get(m_nodes.front()).m_children) {
        auto& grandchildren = document.get(child).m_children;
        content.insert(
          content.end(), grandchildren.begin(), grandchildren.end());
      }
      context.get_snap_service().include(content);
    }
    return true;
  }
  if(auto corner = find_radius_handle(context, position)) {
    m_cursor = ToolCursor();
    m_radius_handles = get_radius_handles(context);
    m_corner = *corner;
    m_radius = std::max(
      std::round(get_corner_radius(m_radius_handles->m_radii, m_corner)),
      m_radius_handles->m_minimum);
    m_radii = std::nullopt;
    m_gesture = Gesture::RADIUS;
    editor.get_history().seal();
    return true;
  }
  if(auto gesture = find_polygon_handle(context, position)) {
    m_polygon = get_polygon_handles(context);
    m_gesture = *gesture;
    m_cursor = *hover(context, position);
    if(m_gesture == Gesture::POLYGON_RADIUS) {
      auto shape = document.get(m_polygon->m_id).get_shape();
      m_radius = place_polygon_radius(std::round(
        std::get<PolygonShape>(shape->m_geometry).m_corner_radius),
        m_polygon->m_maximum, m_polygon->m_angle,
        context.get_zoom()).m_radius;
    }
    editor.get_history().seal();
    return true;
  }
  return false;
}

void SelectionHandles::move(ToolContext& context, const PointerEvent& event) {
  if(m_gesture != Gesture::NONE && !m_is_moved &&
      !is_dragged(m_press_view, event.m_position, DRAG_THRESHOLD)) {
    return;
  }
  m_is_moved = m_gesture != Gesture::NONE;
  if(m_gesture == Gesture::RESIZE) {
    update_resize(context, event);
  } else if(m_gesture == Gesture::ROTATE) {
    update_rotate(context, event);
  } else if(m_gesture == Gesture::RADIUS) {
    update_radius(context, event);
  } else if(m_gesture == Gesture::ENDPOINT) {
    update_endpoint(context, event);
  } else if(m_gesture == Gesture::POLYGON_RADIUS ||
      m_gesture == Gesture::STAR_RATIO) {
    update_polygon(context, event);
  }
}

void SelectionHandles::release(ToolContext& context) {
  finish(context);
}

void SelectionHandles::cancel(ToolContext& context) {
  if(m_gesture != Gesture::NONE && m_is_applied) {
    context.get_editor().undo();
  }
  m_is_applied = false;
  finish(context);
}

bool SelectionHandles::fit_text(ToolContext& context, Point position) {
  auto& document = context.get_document();
  auto nodes = get_movable(context);
  if(nodes.size() != 1 ||
      context.get_editor().get_selection().get_nodes().size() != 1 ||
      !is_area_text(document, nodes.front())) {
    return false;
  }
  auto grab = find_grab(context, position);
  if(!grab || grab->m_action != HandleAction::RESIZE ||
      grab->m_handle != get_adjust_handle(document, nodes.front())) {
    return false;
  }
  auto excess =
    get_excess(document, nodes.front(), context.get_text_measurer());
  if(!excess || std::abs(*excess) <= FIT_TOLERANCE) {
    return true;
  }
  auto commands = std::vector<std::unique_ptr<Command>>();
  commands.push_back(std::make_unique<SetTextFrameCommand>(
    nodes, TextFrameKind::AUTO_HEIGHT, context.get_text_measurer()));
  auto& editor = context.get_editor();
  editor.get_history().seal();
  editor.execute(
    std::make_unique<CompositeCommand>("Resize", std::move(commands)));
  editor.get_history().seal();
  return true;
}

bool SelectionHandles::is_active() const {
  return m_gesture != Gesture::NONE;
}

bool SelectionHandles::is_transforming() const {
  return m_gesture == Gesture::RESIZE || m_gesture == Gesture::ROTATE ||
    m_gesture == Gesture::ENDPOINT;
}

bool SelectionHandles::is_resizing() const {
  return m_gesture == Gesture::RESIZE && m_is_applied;
}

ToolCursor SelectionHandles::get_cursor() const {
  return m_cursor;
}

void SelectionHandles::draw(const ToolContext& context,
    CanvasOverlay& overlay, bool has_radius_handles) const {
  if(m_is_moved &&
      (m_gesture == Gesture::RESIZE || m_gesture == Gesture::ROTATE)) {
    auto box = SelectionBox(m_resized, m_box.m_transform);
    if(m_gesture == Gesture::ROTATE) {
      box = SelectionBox(m_box.m_rect,
        make_rotation(m_angle, m_box.get_center()) * m_box.m_transform);
    }
    if(m_is_scroll_drag) {
      draw_box(context, box, overlay, true);
    } else if(m_nodes.size() == 1 && is_text_frame(
        context.get_document(), m_nodes.front())) {
      draw_outline(context, box, overlay);
    }
    if(m_gesture == Gesture::RESIZE && m_rule == ResizeRule::RESPONSIVE) {
      draw_constraints(context, overlay);
    }
    return;
  } else if(m_is_moved && m_gesture == Gesture::ENDPOINT) {
    return;
  } else if(m_is_moved && m_gesture == Gesture::RADIUS) {
    draw_dragged_radius(context, overlay);
    return;
  } else if(m_is_moved && (m_gesture == Gesture::POLYGON_RADIUS ||
      m_gesture == Gesture::STAR_RATIO)) {
    draw_dragged_polygon(context, overlay);
    return;
  }
  update_cache(context);
  auto& view = context.get_view();
  auto is_greyed = is_locked_selection(context);
  if(is_hidden_selection(context)) {
    auto color = is_greyed ? LOCKED_COLOR : SELECTION_COLOR;
    if(m_cached_outlines.size() > 1) {
      for(auto& outline : m_cached_outlines) {
        add_box_outline(overlay,
          inset_outline(to_view(view, outline.get_corners())), color);
      }
    } else if(m_cached_box) {
      add_box_outline(overlay,
        inset_outline(to_view(view, m_cached_box->get_corners())), color);
    }
    return;
  }
  if(m_cached_outlines.size() > 1) {
    auto color = is_greyed ? LOCKED_COLOR : SELECTION_COLOR;
    for(auto& outline : m_cached_outlines) {
      add_box_outline(
        overlay, inset_outline(to_view(view, outline.get_corners())), color);
    }
  }
  if(is_greyed) {
    if(m_cached_box) {
      draw_locked(context, *m_cached_box, overlay);
    }
    return;
  }
  auto hover = find_hover(context);
  if(auto line = get_line_handles(context)) {
    for(auto i = std::size_t(0); i != line->m_points.size(); ++i) {
      auto fill = HANDLE_FILL;
      if(hover.m_gesture == Gesture::ENDPOINT && hover.m_index == i) {
        fill = SELECTION_COLOR;
      }
      add_handle(overlay, line->m_points[i],
        HandleLayout::HANDLE_OUTER_RADIUS, fill, SELECTION_COLOR);
    }
    return;
  }
  if(m_cached_box) {
    draw_box(
      context, *m_cached_box, overlay, !get_movable(context).empty());
    if(auto instance = find_selected_instance(context)) {
      auto corners = to_view(view, m_cached_box->get_corners());
      if(distance(corners[0], corners[1]) >= COMPONENT_BADGE_SIDE ||
          distance(corners[0], corners[3]) >= COMPONENT_BADGE_SIDE) {
        auto& id = context.get_editor().get_selection().get_nodes().front();
        add_component_badge(overlay, corners[0], std::atan2(
          corners[1].m_y - corners[0].m_y, corners[1].m_x - corners[0].m_x),
          instance->m_is_main,
          has_instance_overrides(context.get_document(), id));
      }
    }
  }
  if(!has_radius_handles) {
    return;
  }
  if(auto handles = get_radius_handles(context)) {
    for(auto i = std::size_t(0); i != handles->m_points.size(); ++i) {
      if(handles->m_is_shown[i]) {
        add_radius_handle(overlay, handles->m_points[i],
          hover.m_gesture == Gesture::RADIUS && hover.m_index == i);
      }
    }
  }
  if(auto polygon = get_polygon_handles(context)) {
    if(polygon->m_is_radius_shown) {
      add_radius_handle(overlay, polygon->m_radius_handle,
        hover.m_gesture == Gesture::POLYGON_RADIUS);
    }
    if(polygon->m_is_star_shown) {
      add_star_handle(overlay, polygon->m_star_handle,
        hover.m_gesture == Gesture::STAR_RATIO);
    }
  }
}

void SelectionHandles::draw_outline(const ToolContext& context,
    const SelectionBox& box, CanvasOverlay& overlay) const {
  auto& document = context.get_document();
  auto& nodes = context.get_editor().get_selection().get_nodes();
  auto color = SELECTION_COLOR;
  auto dashes = std::array<bool, 4>();
  if(nodes.size() == 1) {
    auto node = find_displayed(document, nodes.front());
    auto group = node ? node->get_group() : nullptr;
    if(group && group->m_repeat_grid) {
      color = GRID_COLOR;
      dashes.fill(true);
    } else if(group && group->m_component_instance) {
      color = GRID_COLOR;
    } else if(group && group->m_scroll_group) {
      auto direction = group->m_scroll_group->m_direction;
      auto is_vertical = direction != ScrollDirection::HORIZONTAL;
      auto is_horizontal = direction != ScrollDirection::VERTICAL;
      dashes = {is_vertical, is_horizontal, is_vertical, is_horizontal};
    } else if(is_area_text(document, nodes.front())) {
      if(document.get(nodes.front()).get_text()->m_is_flipped_vertically) {
        dashes[0] = true;
      } else {
        dashes[2] = true;
      }
    }
  }
  auto corners = to_view(context.get_view(), box.get_corners());
  if(nodes.size() != 1 || !is_area_text(document, nodes.front())) {
    corners = inset_outline(corners);
  }
  auto size = context.get_size();
  add_box_outline(overlay, corners, color, dashes,
    Rect(0, 0, size.m_width, size.m_height));
}

void SelectionHandles::update_cache(const ToolContext& context) const {
  auto& nodes = context.get_editor().get_selection().get_nodes();
  if(m_revision == context.get_revision() && m_cached_nodes == nodes) {
    return;
  }
  m_revision = context.get_revision();
  m_cached_nodes = nodes;
  m_movable_nodes = get_movable_nodes(context);
  auto& document = context.get_document();
  auto& measurer = context.get_text_measurer();
  auto memo = BoundsMemo(document, context.get_bounds_cache(), measurer);
  m_cached_box = get_selection_box(document, nodes, measurer);
  m_is_overflowing =
    nodes.size() == 1 && has_hidden_lines(document, nodes.front());
  m_cached_outlines.clear();
  if(nodes.size() > 1) {
    for(auto& id : get_top_level(document, nodes)) {
      if(m_cached_outlines.size() == MAXIMUM_OUTLINES) {
        break;
      }
      if(auto box = get_selection_box(document, std::vector{id}, measurer)) {
        m_cached_outlines.push_back(*box);
      }
    }
  }
}

const std::vector<NodeId>& SelectionHandles::get_movable(
    const ToolContext& context) const {
  update_cache(context);
  return m_movable_nodes;
}

bool SelectionHandles::is_locked_selection(const ToolContext& context) const {
  auto& nodes = context.get_editor().get_selection().get_nodes();
  return !nodes.empty() && get_movable(context).empty() &&
    std::any_of(nodes.begin(), nodes.end(), [&] (const auto& id) {
      return is_locked_node(context.get_document(), id);
    });
}

NodeId SelectionHandles::find_badged(const ToolContext& context) const {
  if(!is_locked_selection(context) || is_hidden_selection(context)) {
    return NodeId();
  }
  update_cache(context);
  auto& document = context.get_document();
  auto& id = context.get_editor().get_selection().get_nodes().front();
  auto node = document.find(id);
  if(!m_cached_box || !node || !node->m_header.m_is_locked ||
      (!node->m_parent.is_nil() && is_locked_node(document, node->m_parent))) {
    return NodeId();
  }
  auto size =
    get_size(to_view(context.get_view(), m_cached_box->get_corners()));
  if(size.m_width < LOCK_BADGE_SIDE && size.m_height < LOCK_BADGE_SIDE) {
    return NodeId();
  }
  return id;
}

NodeId SelectionHandles::find_lock_badge(
    const ToolContext& context, Point position) const {
  auto id = find_badged(context);
  if(id.is_nil() || distance(position,
      get_view_point(context, *m_cached_box, Handle::TOP_LEFT)) >
        LOCK_BADGE_RADIUS) {
    return NodeId();
  }
  return id;
}

SelectionHandles::Hover SelectionHandles::find_hover(
    const ToolContext& context) const {
  if(!m_hover) {
    return Hover(Gesture::NONE, 0);
  } else if(auto endpoint = find_endpoint(context, *m_hover)) {
    return Hover(Gesture::ENDPOINT, *endpoint);
  } else if(auto grab = find_grab(context, *m_hover)) {
    if(grab->m_action == HandleAction::RESIZE) {
      return Hover(
        Gesture::RESIZE, static_cast<std::size_t>(grab->m_handle));
    }
    return Hover(Gesture::ROTATE, static_cast<std::size_t>(grab->m_handle));
  } else if(auto corner = find_radius_handle(context, *m_hover)) {
    return Hover(Gesture::RADIUS, *corner);
  } else if(auto gesture = find_polygon_handle(context, *m_hover)) {
    return Hover(*gesture, 0);
  }
  return Hover(Gesture::NONE, 0);
}

HandleLayout SelectionHandles::get_layout(
    const ToolContext& context, const SelectionBox& box) const {
  return get_handle_layout(context.get_document(), get_movable(context),
    get_size(to_view(context.get_view(), box.get_corners())),
    context.get_zoom(), m_scroll_handle);
}

std::optional<HandleHit> SelectionHandles::find_grab(
    const ToolContext& context, Point position) const {
  auto box = get_box(context);
  if(!box || get_movable(context).empty() ||
      get_line_handles(context)) {
    return std::nullopt;
  }
  auto frame = get_frame(to_view(context.get_view(), box->get_corners()));
  return get_layout(context, *box).find(
    frame.m_size, context.get_zoom(), to_frame(frame, position));
}

std::optional<SelectionHandles::RadiusHandles>
    SelectionHandles::get_radius_handles(const ToolContext& context) const {
  auto& document = context.get_document();
  auto& nodes = context.get_editor().get_selection().get_nodes();
  if(nodes.size() != 1 || get_movable(context).size() != 1) {
    return std::nullopt;
  }
  auto node = document.find(nodes.front());
  auto shape = node ? node->get_shape() : nullptr;
  auto rectangle =
    shape ? std::get_if<RectangleShape>(&shape->m_geometry) : nullptr;
  if(!rectangle) {
    return std::nullopt;
  }
  auto& rect = rectangle->m_bounds;
  auto transform = get_world_transform(document, node->get_id());
  auto& view = context.get_view();
  auto scale = std::sqrt(std::abs((view * transform).get_determinant()));
  if(!(rect.m_width * scale >= RADIUS_HANDLE_SIDE) ||
      !(rect.m_height * scale >= RADIUS_HANDLE_SIDE)) {
    return std::nullopt;
  }
  auto handles = RadiusHandles(node->get_id(), rect, transform,
    clamp_corner_radii(rectangle->m_radii, rect.get_size()),
    std::min(rect.m_width, rect.m_height) / 2, RADIUS_HANDLE_INSET / scale,
    std::array<Point, 4>(), std::array<bool, 4>({true, true, true, true}));
  auto frame =
    get_frame(to_view(view, SelectionBox(rect, transform).get_corners()));
  auto centers = std::array<Point, 4>();
  for(auto i = std::size_t(0); i != handles.m_points.size(); ++i) {
    auto inset =
      std::max(get_corner_radius(handles.m_radii, i), handles.m_minimum);
    centers[i] = context.to_view(
      transform.map(get_corner_point(rect, i) + get_inward(i) * inset));
    handles.m_points[i] = snap_radius_handle(frame, centers[i], i);
  }
  auto& shown = handles.m_is_shown;
  auto hide_overlap = [&] (std::size_t kept, std::size_t hidden) {
    if(shown[kept] && shown[hidden] &&
        distance(centers[kept], centers[hidden]) < RADIUS_OVERLAP) {
      shown[hidden] = false;
      handles.m_overlaps[kept].push_back(hidden);
    }
  };
  hide_overlap(0, 3);
  hide_overlap(2, 1);
  hide_overlap(0, 1);
  hide_overlap(2, 3);
  hide_overlap(0, 2);
  hide_overlap(1, 3);
  auto side = std::min(rect.m_width, rect.m_height) * scale;
  auto box = SelectionBox(rect, transform);
  auto layout = get_layout(context, box);
  auto reach = HandleLayout::HANDLE_OUTER_RADIUS + RADIUS_HANDLE_RADIUS;
  for(auto i = std::size_t(0); i != handles.m_points.size(); ++i) {
    auto radius = get_corner_radius(handles.m_radii, i) * scale;
    if(radius + RADIUS_HANDLE_RADIUS > side) {
      shown[i] = false;
    }
    for(auto handle : HANDLES) {
      if(layout.is_resizer(handle)) {
        auto offset = get_handle_center(context, box, handle) - centers[i];
        if(std::abs(offset.m_x) < reach && std::abs(offset.m_y) < reach) {
          shown[i] = false;
        }
      }
    }
  }
  return handles;
}

std::optional<std::size_t> SelectionHandles::find_radius_handle(
    const ToolContext& context, Point position) const {
  auto handles = get_radius_handles(context);
  if(!handles) {
    return std::nullopt;
  }
  for(auto i : RADIUS_STACKING) {
    if(handles->m_is_shown[i] && distance(handles->m_points[i], position) <=
        HandleLayout::HANDLE_REACH) {
      return i;
    }
  }
  return std::nullopt;
}

std::optional<SelectionHandles::PolygonHandles>
    SelectionHandles::get_polygon_handles(const ToolContext& context) const {
  auto& document = context.get_document();
  auto& nodes = context.get_editor().get_selection().get_nodes();
  if(nodes.size() != 1 || get_movable(context).size() != 1) {
    return std::nullopt;
  }
  auto node = document.find(nodes.front());
  auto shape = node ? node->get_shape() : nullptr;
  auto polygon =
    shape ? std::get_if<PolygonShape>(&shape->m_geometry) : nullptr;
  if(!polygon) {
    return std::nullopt;
  }
  auto vertices = get_polygon_vertices(*polygon);
  if(vertices.size() < 3) {
    return std::nullopt;
  }
  auto count = polygon->m_corner_count;
  auto is_star = polygon->m_star_ratio < 100 &&
    vertices.size() == 2 * static_cast<std::size_t>(count);
  auto center = Point(0, 0);
  auto corners = 0;
  auto low = vertices.front();
  auto high = vertices.front();
  for(auto i = std::size_t(0); i != vertices.size(); ++i) {
    low = Point(std::min(low.m_x, vertices[i].m_x),
      std::min(low.m_y, vertices[i].m_y));
    high = Point(std::max(high.m_x, vertices[i].m_x),
      std::max(high.m_y, vertices[i].m_y));
    if(!is_star || i % 2 == 0) {
      center = center + vertices[i];
      ++corners;
    }
  }
  center = center / corners;
  auto bounds =
    Rect(low.m_x, low.m_y, high.m_x - low.m_x, high.m_y - low.m_y);
  auto maximum = get_maximum_polygon_radius(vertices);
  auto radius = std::min(maximum, polygon->m_corner_radius);
  auto angle = get_angle_at(vertices.back(), vertices[0], vertices[1]);
  auto middle = (vertices[0] + vertices[is_star ? 2 : 1]) / 2;
  auto transform = get_world_transform(document, node->get_id());
  auto zoom = context.get_zoom();
  auto handles = PolygonHandles(node->get_id(), transform, vertices, center,
    middle, count, radius, maximum, polygon->m_star_ratio, angle,
    Point(0, 0), Point(0, 0), true, true);
  auto position =
    place_polygon_radius(radius, maximum, angle, zoom).m_reach;
  auto half = std::sin(angle / 2);
  if(m_gesture == Gesture::POLYGON_RADIUS && m_is_moved) {
    position = half != 0 ? radius / half : 0.0;
  }
  auto is_bisected = count % 2 == 0 && count != 4;
  auto local = Point(bounds.m_x + bounds.m_width / 2, bounds.m_y + position);
  if(is_bisected) {
    auto before = vertices.back() - vertices[0];
    auto after = vertices[1] - vertices[0];
    auto bisector = before / std::max(length(before), 1e-12) +
      after / std::max(length(after), 1e-12);
    if(length(bisector) > 0) {
      local = vertices[0] + bisector / length(bisector) * position;
    }
  }
  auto to_screen = [&] (Point point) {
    return context.to_view(transform.map(point));
  };
  handles.m_radius_handle = to_screen(local);
  auto direction = middle - center;
  auto base = length(direction);
  auto extra = 0.0;
  if(is_star && polygon->m_star_ratio != 0) {
    auto inner = std::sin(get_angle_at(vertices[0], vertices[1],
      vertices[2]) / 2);
    if(inner != 0) {
      extra = radius / inner - radius;
    }
  }
  if(base > 0) {
    handles.m_star_handle = to_screen(center + direction / base *
      (polygon->m_star_ratio / 100 * base + extra));
  } else {
    handles.m_star_handle = to_screen(center);
  }
  auto box = get_box(context);
  if(!box) {
    return std::nullopt;
  }
  auto size = get_size(to_view(context.get_view(), box->get_corners()));
  auto side = std::min(size.m_width, size.m_height);
  if(is_bisected) {
    side = std::min(size.m_width / 2, side);
  }
  if(2 * POLYGON_RADIUS_INSET > side) {
    handles.m_is_radius_shown = false;
    handles.m_is_star_shown = false;
    return handles;
  }
  auto first = to_screen(vertices[0]);
  if(get_line_distance(handles.m_radius_handle, to_screen(vertices.back()),
      first) < RADIUS_HANDLE_RADIUS && get_line_distance(
        handles.m_radius_handle, first, to_screen(vertices[1])) <
          RADIUS_HANDLE_RADIUS) {
    handles.m_is_radius_shown = false;
  }
  auto layout = get_layout(context, *box);
  auto resizers = std::vector<Point>();
  for(auto handle : HANDLES) {
    if(layout.is_resizer(handle)) {
      resizers.push_back(get_handle_center(context, *box, handle));
    }
  }
  auto reach = HandleLayout::HANDLE_OUTER_RADIUS + RADIUS_HANDLE_RADIUS;
  for(auto& resizer : resizers) {
    if(std::abs(resizer.m_x - handles.m_radius_handle.m_x) < reach &&
        std::abs(resizer.m_y - handles.m_radius_handle.m_y) < reach) {
      handles.m_is_radius_shown = false;
    }
  }
  if(!is_star && radius > 0) {
    auto edge = vertices[1] - vertices[0];
    auto extent = length(edge);
    auto start_tangent = std::tan(angle / 2);
    auto end_tangent = std::tan(
      get_angle_at(vertices[0], vertices[1], vertices[2 % vertices.size()]) /
        2);
    if(extent > 0 && start_tangent > 0 && end_tangent > 0) {
      auto unit = edge / extent;
      auto start = vertices[0] + unit * (radius / start_tangent);
      auto end = vertices[1] - unit * (radius / end_tangent);
      auto is_inside = [] (double value, double low, double high) {
        return std::min(low, high) < value && value < std::max(low, high);
      };
      if(!is_inside(middle.m_x, start.m_x, end.m_x) ||
          !is_inside(middle.m_y, start.m_y, end.m_y)) {
        handles.m_is_star_shown = false;
      }
    }
  }
  auto clearance = STAR_RATIO_HANDLE_RADIUS +
    HandleLayout::HANDLE_OUTER_RADIUS + HANDLE_OVERLAP;
  if(handles.m_is_radius_shown && distance(handles.m_star_handle,
      handles.m_radius_handle) < STAR_RATIO_HANDLE_RADIUS +
        RADIUS_HANDLE_RADIUS + HANDLE_OVERLAP) {
    handles.m_is_star_shown = false;
  }
  for(auto& resizer : resizers) {
    if(distance(handles.m_star_handle, resizer) < clearance) {
      handles.m_is_star_shown = false;
    }
  }
  if(m_hover && m_gesture != Gesture::STAR_RATIO) {
    if(auto inverse = invert(transform)) {
      auto pointer = inverse->map(context.to_document(*m_hover));
      if(!bounds.contains(pointer)) {
        handles.m_is_star_shown = false;
      }
    }
  }
  return handles;
}

std::optional<SelectionHandles::Gesture>
    SelectionHandles::find_polygon_handle(
      const ToolContext& context, Point position) const {
  auto handles = get_polygon_handles(context);
  if(!handles) {
    return std::nullopt;
  }
  if(handles->m_is_star_shown && distance(handles->m_star_handle,
      position) <= STAR_RATIO_HANDLE_RADIUS) {
    return Gesture::STAR_RATIO;
  } else if(handles->m_is_radius_shown && distance(
      handles->m_radius_handle, position) <= HandleLayout::HANDLE_REACH) {
    return Gesture::POLYGON_RADIUS;
  }
  return std::nullopt;
}

void SelectionHandles::update_polygon(
    ToolContext& context, const PointerEvent& event) {
  auto inverse = invert(m_polygon->m_transform);
  if(!inverse) {
    return;
  }
  auto local = inverse->map(context.to_document(event.m_position));
  auto nodes = std::vector{m_polygon->m_id};
  if(m_gesture == Gesture::POLYGON_RADIUS) {
    auto count = m_polygon->m_corner_count;
    auto factor = 1.0;
    if(count % 2 != 0 || count == 4) {
      factor = std::sin(m_polygon->m_angle / 2);
    }
    auto offset = local.m_y - inverse->map(m_press_document).m_y;
    auto radius = std::round(std::min(m_polygon->m_maximum,
      std::max(m_radius + offset * factor, 0.0)));
    m_is_applied = static_cast<bool>(context.get_editor().merge(
      std::make_unique<SetCornerRadiusCommand>(std::move(nodes), radius)));
  } else {
    auto direction = m_polygon->m_middle - m_polygon->m_center;
    auto squared = dot(direction, direction);
    auto ratio = SMALLEST_STAR_RATIO;
    auto projection = squared > 0 ?
      dot(local - m_polygon->m_center, direction) / squared : 0.0;
    if(projection >= 0) {
      auto step =
        is_shift(event.m_modifiers) ? STAR_RATIO_LARGE_STEP : STAR_RATIO_STEP;
      ratio = std::clamp(std::round(100 * projection / step) * step,
        SMALLEST_STAR_RATIO, LARGEST_STAR_RATIO);
      if(auto snap = get_star_snap(m_polygon->m_corner_count);
          snap && ratio != LARGEST_STAR_RATIO &&
            std::abs(ratio - *snap) <= STAR_RATIO_SNAP) {
        ratio = *snap;
      }
    }
    m_is_applied = static_cast<bool>(context.get_editor().merge(
      std::make_unique<SetStarRatioCommand>(std::move(nodes), ratio)));
  }
}

void SelectionHandles::draw_dragged_polygon(
    const ToolContext& context, CanvasOverlay& overlay) const {
  auto handles = get_polygon_handles(context);
  if(!handles) {
    return;
  }
  if(m_gesture == Gesture::POLYGON_RADIUS) {
    add_radius_handle(overlay, handles->m_radius_handle, true);
    return;
  }
  auto& vertices = handles->m_vertices;
  auto snap = get_star_snap(handles->m_corner_count);
  auto is_snapped = handles->m_ratio == LARGEST_STAR_RATIO ||
    (snap && std::abs(handles->m_ratio - *snap) < 1e-9);
  if(is_snapped) {
    auto add_edge = [&] (std::size_t start, std::size_t end) {
      if(end >= vertices.size()) {
        return;
      }
      auto first = vertices[start];
      auto second = vertices[end];
      auto edge = second - first;
      auto extent = length(edge);
      if(handles->m_radius > 0 && extent > 0) {
        auto count = vertices.size();
        auto start_tangent = std::tan(get_angle_at(
          vertices[(start + count - 1) % count], first, second) / 2);
        auto end_tangent = std::tan(get_angle_at(
          first, second, vertices[(end + 1) % count]) / 2);
        if(start_tangent > 0 && end_tangent > 0) {
          first = first + edge / extent * (handles->m_radius / start_tangent);
          second = second - edge / extent * (handles->m_radius / end_tangent);
        }
      }
      overlay.m_shapes.push_back(make_overlay_line(
        context.to_view(handles->m_transform.map(first)),
        context.to_view(handles->m_transform.map(second)), LINE_WIDTH,
        SNAP_LINE_COLOR));
    };
    add_edge(0, 1);
    if(handles->m_ratio != LARGEST_STAR_RATIO) {
      add_edge(3, 4);
    }
  }
  add_star_handle(overlay, handles->m_star_handle, true);
}

std::optional<SelectionHandles::LineHandles>
    SelectionHandles::get_line_handles(const ToolContext& context) const {
  auto& document = context.get_document();
  auto& nodes = context.get_editor().get_selection().get_nodes();
  if(nodes.size() != 1 || get_movable(context).size() != 1) {
    return std::nullopt;
  }
  auto node = document.find(nodes.front());
  auto shape = node ? node->get_shape() : nullptr;
  auto line = shape ? std::get_if<LineShape>(&shape->m_geometry) : nullptr;
  if(!line) {
    return std::nullopt;
  }
  auto transform = get_world_transform(document, node->get_id());
  return LineHandles(node->get_id(), std::array<Point, 2>({
    context.to_view(transform.map(line->m_start)),
    context.to_view(transform.map(line->m_end))}));
}

std::optional<std::size_t> SelectionHandles::find_endpoint(
    const ToolContext& context, Point position) const {
  auto handles = get_line_handles(context);
  if(!handles) {
    return std::nullopt;
  }
  for(auto i = handles->m_points.size(); i-- != 0;) {
    if(distance(handles->m_points[i], position) <=
        HandleLayout::HANDLE_REACH) {
      return i;
    }
  }
  return std::nullopt;
}

void SelectionHandles::begin_endpoint(ToolContext& context,
    const LineHandles& handles, std::size_t endpoint) {
  auto& document = context.get_document();
  auto& node = document.get(handles.m_id);
  auto& line = std::get<LineShape>(node.get_shape()->m_geometry);
  auto& transform = node.m_header.m_transform;
  m_gesture = Gesture::ENDPOINT;
  m_cursor = ToolCursor();
  m_line = handles.m_id;
  m_endpoint = endpoint;
  m_parent_transform = get_world_transform(document, node.m_parent);
  m_fixed = transform.map(endpoint == 0 ? line.m_end : line.m_start);
  m_dragged = transform.map(endpoint == 0 ? line.m_start : line.m_end);
  auto fixed = m_parent_transform.map(m_fixed);
  m_is_coordinate_snapped = fixed.m_x == std::round(fixed.m_x) &&
    fixed.m_y == std::round(fixed.m_y);
  context.get_editor().get_history().seal();
  context.get_snap_service().begin(node.m_parent, std::vector{m_line});
}

void SelectionHandles::update_resize(
    ToolContext& context, const PointerEvent& event) {
  auto inverse = invert(m_box.m_transform);
  if(!inverse) {
    return;
  }
  auto local =
    inverse->map(context.to_document(event.m_position)) + m_grab_offset;
  auto& transform = m_box.m_transform;
  auto is_translation = transform.m_a == 1 && transform.m_b == 0 &&
    transform.m_c == 0 && transform.m_d == 1;
  if(is_translation) {
    local = Point(std::round(local.m_x + transform.m_tx) - transform.m_tx,
      std::round(local.m_y + transform.m_ty) - transform.m_ty);
  }
  auto& document = context.get_document();
  auto is_flippable = std::none_of(m_nodes.begin(), m_nodes.end(),
    [&] (const auto& id) {
      return is_artboard(document, id);
    });
  auto is_shift_held = is_shift(event.m_modifiers);
  auto is_locked = m_nodes.size() == 1 &&
    get_displayed_header(document, m_nodes.front()).m_aspect_lock;
  auto is_proportional = is_shift_held || is_locked;
  if(is_responsive(document, m_nodes)) {
    is_proportional = (is_shift_held && is_corner(m_handle)) || is_locked;
  }
  if(m_nodes.size() == 1 && is_point_text(document, m_nodes.front())) {
    is_proportional = true;
  } else if(m_is_scroll_drag) {
    is_proportional = false;
  }
  auto is_centered = is_alt(event.m_modifiers);
  auto is_box_snapped =
    is_translation && !m_is_scroll_drag && (is_proportional || is_centered);
  if(transform.m_b == 0 && transform.m_c == 0 && !is_box_snapped) {
    local = inverse->map(context.get_snap_service().snap_point(
      transform.map(local), get_snap_axes(m_handle), event.m_modifiers));
  }
  auto rule = ResizeRule::RESPONSIVE;
  if(is_shift_held && !std::all_of(m_nodes.begin(), m_nodes.end(),
      [&] (const auto& id) {
        return get_displayed_header(document, id).m_constraints.m_is_enabled &&
          !find_instance(document, id).is_nil();
      })) {
    rule = ResizeRule::SUPPRESSED;
  }
  auto aspect = std::optional<Size>();
  if(is_proportional) {
    aspect = m_box.m_rect.get_size();
    if(m_nodes.size() == 1) {
      auto& lock =
        get_displayed_header(document, m_nodes.front()).m_aspect_lock;
      if(lock && lock->m_width > 0 && lock->m_height > 0) {
        aspect = *lock;
      }
    }
  }
  auto rect = resize(m_box.m_rect, m_handle, local, is_proportional,
    is_centered, is_flippable && !m_is_scroll_drag,
    m_is_scroll_drag ? MINIMUM_VIEWPORT : MINIMUM_SIZE, aspect);
  if(is_box_snapped && rect.m_width != 0 && rect.m_height != 0) {
    rect = snap_sides(context, rect, aspect, is_centered, event.m_modifiers);
  }
  if(transform.m_b == 0 && transform.m_c == 0) {
    context.get_snap_service().place(transform.map(rect));
  }
  if(rect == m_resized && rule == m_rule) {
    return;
  }
  auto& editor = context.get_editor();
  if(m_is_applied) {
    editor.undo();
    m_is_applied = false;
  }
  m_resized = rect;
  m_rule = rule;
  if(rect == m_box.m_rect) {
    return;
  }
  if(m_is_scroll_drag) {
    if(editor.execute(
        std::make_unique<SetScrollViewportCommand>(m_nodes.front(), rect))) {
      m_is_applied = true;
    }
    return;
  }
  auto& measurer = context.get_text_measurer();
  auto mapping =
    transform * make_rect_mapping(m_box.m_rect, rect) * *inverse;
  auto transformation = std::make_unique<TransformCommand>(
    m_nodes, mapping, "Resize", TransformMode::DRAG, rule, measurer);
  transformation->set_memo(m_memo);
  auto command = std::unique_ptr<Command>(std::move(transformation));
  if(m_nodes.size() == 1 &&
      (m_handle == Handle::TOP || m_handle == Handle::BOTTOM) &&
      is_auto_height_text(document, m_nodes.front())) {
    auto commands = std::vector<std::unique_ptr<Command>>();
    commands.push_back(std::make_unique<SetTextFrameCommand>(
      m_nodes, TextFrameKind::FIXED_SIZE, measurer));
    commands.push_back(std::move(command));
    command = std::make_unique<CompositeCommand>("Resize", std::move(commands));
  }
  if(editor.execute(std::move(command))) {
    m_is_applied = true;
  }
}

Rect SelectionHandles::snap_sides(ToolContext& context, const Rect& rect,
    const std::optional<Size>& aspect, bool is_centered,
    Qt::KeyboardModifiers modifiers) const {
  auto is_flipped_x = rect.m_width < 0;
  auto is_flipped_y = rect.m_height < 0;
  auto is_left = m_handle == Handle::TOP_LEFT || m_handle == Handle::LEFT ||
    m_handle == Handle::BOTTOM_LEFT;
  auto is_right = m_handle == Handle::TOP_RIGHT ||
    m_handle == Handle::RIGHT || m_handle == Handle::BOTTOM_RIGHT;
  auto is_top = m_handle == Handle::TOP_LEFT || m_handle == Handle::TOP ||
    m_handle == Handle::TOP_RIGHT;
  auto is_bottom = m_handle == Handle::BOTTOM_LEFT ||
    m_handle == Handle::BOTTOM || m_handle == Handle::BOTTOM_RIGHT;
  if(is_flipped_x) {
    std::swap(is_left, is_right);
  }
  if(is_flipped_y) {
    std::swap(is_top, is_bottom);
  }
  auto get_side = [&] (bool is_start, bool is_end) {
    if(!is_start && !is_end) {
      return aspect ? SnapSide::CENTER : SnapSide::NONE;
    } else if(is_centered) {
      return SnapSide::CENTER;
    } else if(is_start) {
      return SnapSide::START;
    }
    return SnapSide::END;
  };
  auto horizontal = get_side(is_left, is_right);
  auto vertical = get_side(is_top, is_bottom);
  auto origin = Point(m_box.m_transform.m_tx, m_box.m_transform.m_ty);
  auto box = Rect(rect.m_x + std::min(rect.m_width, 0.0) + origin.m_x,
    rect.m_y + std::min(rect.m_height, 0.0) + origin.m_y,
    std::abs(rect.m_width), std::abs(rect.m_height));
  auto snapped = context.get_snap_service().snap_box(
    box, horizontal, vertical, aspect, modifiers);
  auto original = m_box.m_rect;
  auto is_whole = [] (double value) {
    return value == std::round(value);
  };
  auto is_aligned = is_whole(original.m_x + origin.m_x) &&
    is_whole(original.m_y + origin.m_y) && is_whole(original.m_width) &&
    is_whole(original.m_height);
  auto round = [] (double& position, double& length, double offset,
      SnapSide side) {
    if(side == SnapSide::NONE) {
      return;
    }
    auto size = std::max(length, 1.0);
    if(side == SnapSide::CENTER) {
      size /= 2;
      offset /= 2;
    }
    size = std::floor(size - offset + 0.5) + offset;
    if(side == SnapSide::CENTER) {
      position += length / 2 - size;
      length = 2 * size;
    } else if(side == SnapSide::START) {
      position += length - size;
      length = size;
    } else {
      length = size;
    }
  };
  if(is_aligned || (snapped.m_x == box.m_x &&
      snapped.m_width == box.m_width)) {
    round(snapped.m_x, snapped.m_width, original.m_width, horizontal);
  }
  if(is_aligned || (snapped.m_y == box.m_y &&
      snapped.m_height == box.m_height)) {
    round(snapped.m_y, snapped.m_height, original.m_height, vertical);
  }
  auto result = Rect(snapped.m_x - origin.m_x, snapped.m_y - origin.m_y,
    snapped.m_width, snapped.m_height);
  if(is_flipped_x) {
    result.m_x += result.m_width;
    result.m_width = -result.m_width;
  }
  if(is_flipped_y) {
    result.m_y += result.m_height;
    result.m_height = -result.m_height;
  }
  return result;
}

void SelectionHandles::update_rotate(
    ToolContext& context, const PointerEvent& event) {
  auto center = m_box.get_center();
  m_cursor = ToolCursor(CursorKind::ROTATE,
    get_angle(context.to_view(center), event.m_position));
  auto start = m_press_document - center;
  auto current = context.to_document(event.m_position) - center;
  if(start == Point(0, 0) || current == Point(0, 0)) {
    return;
  }
  auto raw = std::atan2(current.m_y, current.m_x) -
    std::atan2(start.m_y, start.m_x);
  m_raw_angle += normalize(raw - m_raw_angle);
  auto degrees = std::fmod(m_raw_angle * 180 / std::numbers::pi, 360);
  if(degrees < 0) {
    degrees += 360;
  }
  if(!m_rotation_drag) {
    return;
  }
  m_rotation_drag->update(degrees, is_shift(event.m_modifiers));
  auto angle = m_rotation_drag->get_turn() * std::numbers::pi / 180;
  if(m_is_applied && angle == m_angle) {
    return;
  }
  auto& editor = context.get_editor();
  if(m_is_applied) {
    editor.undo();
    m_is_applied = false;
  }
  m_angle = angle;
  auto& document = context.get_document();
  auto command = std::unique_ptr<TransformCommand>();
  if(m_nodes.size() == 1 && is_repeat_grid(document, m_nodes.front())) {
    command = std::make_unique<TransformCommand>(m_nodes,
      make_rotation(angle, center), "Rotate Repeat Grid",
      TransformMode::ROTATE);
    command->set_rotations(m_rotation_drag->get_rotations());
  } else {
    command = make_rotate_command(
      m_nodes, angle, center, m_rotation_drag->get_rotations());
  }
  auto& fractions = m_rotation_drag->get_fractions();
  if(std::any_of(fractions.begin(), fractions.end(),
      [] (const auto& fraction) { return fraction != 0; })) {
    auto adjustments = std::vector<Matrix>();
    for(auto fraction : fractions) {
      adjustments.push_back(
        make_rotation(-fraction * std::numbers::pi / 180, center));
    }
    command->set_adjustments(std::move(adjustments));
  }
  m_is_applied = static_cast<bool>(editor.execute(std::move(command)));
}

void SelectionHandles::update_radius(
    ToolContext& context, const PointerEvent& event) {
  auto inverse = invert(m_radius_handles->m_transform);
  if(!inverse) {
    return;
  }
  auto offset = inverse->map(context.to_document(event.m_position)) -
    inverse->map(m_press_document);
  auto& handles = *m_radius_handles;
  auto is_corner = is_alt(event.m_modifiers);
  if(!m_radii) {
    auto& radii = handles.m_radii;
    if(is_corner) {
      m_radii = CornerRadii(std::round(radii.m_top_left),
        std::round(radii.m_top_right), std::round(radii.m_bottom_right),
        std::round(radii.m_bottom_left));
    } else {
      auto radius = std::round(radii.m_top_left);
      m_radii = CornerRadii(radius, radius, radius, radius);
    }
  }
  auto drag = [&] (std::size_t corner, bool is_corner) {
    auto limit = handles.m_limit;
    if(is_corner) {
      limit = get_corner_limit(handles.m_rect, *m_radii, corner);
    }
    auto inward = get_inward(corner);
    return std::round(std::min(limit, std::max(m_radius +
      std::max(offset.m_x * inward.m_x, offset.m_y * inward.m_y), 0.0)));
  };
  auto radius = drag(m_corner, is_corner);
  if(radius == m_radius) {
    auto overlaps = std::vector<std::size_t>();
    auto pending = std::vector{m_corner};
    while(!pending.empty()) {
      auto corner = pending.back();
      pending.pop_back();
      for(auto overlap : handles.m_overlaps[corner]) {
        if(overlap != m_corner && std::ranges::find(overlaps, overlap) ==
            overlaps.end()) {
          overlaps.push_back(overlap);
          pending.push_back(overlap);
        }
      }
    }
    auto change = 0.0;
    auto switched = std::optional<std::size_t>();
    for(auto overlap : overlaps) {
      auto candidate = drag(overlap, false);
      if(std::abs(m_radius - candidate) > change) {
        change = std::abs(m_radius - candidate);
        radius = candidate;
        switched = overlap;
      }
    }
    if(switched) {
      m_corner = *switched;
      m_radius = std::max(std::round(get_corner_radius(clamp_corner_radii(
        *m_radii, handles.m_rect.get_size()), m_corner)), handles.m_minimum);
      handles.m_overlaps = {};
    }
  } else {
    handles.m_overlaps = {};
  }
  auto nodes = std::vector{handles.m_id};
  if(is_corner) {
    set_corner_radius(*m_radii, m_corner, radius);
    m_is_applied = static_cast<bool>(context.get_editor().merge(
      std::make_unique<SetCornerRadiusCommand>(std::move(nodes), *m_radii)));
  } else {
    m_radii = CornerRadii(radius, radius, radius, radius);
    m_is_applied = static_cast<bool>(context.get_editor().merge(
      std::make_unique<SetCornerRadiusCommand>(std::move(nodes), radius)));
  }
}

void SelectionHandles::update_endpoint(
    ToolContext& context, const PointerEvent& event) {
  auto& document = context.get_document();
  auto inverse = invert(m_parent_transform);
  auto node = document.find(m_line);
  if(!inverse || !node || !node->get_shape()) {
    return;
  }
  auto is_constrained = is_shift(event.m_modifiers);
  auto is_mirrored = is_alt(event.m_modifiers);
  auto point = inverse->map(context.to_document(event.m_position));
  auto anchor = m_fixed;
  if(is_mirrored) {
    anchor = (m_fixed + m_dragged) / 2;
  }
  auto delta = point - anchor;
  auto end = point;
  if(is_constrained) {
    delta = constrain_drag(delta);
    end = anchor + delta;
  }
  auto start = anchor;
  if(is_mirrored) {
    start = anchor - delta;
  }
  auto is_horizontal = start.m_y == end.m_y;
  auto is_vertical = start.m_x == end.m_x;
  auto ends = context.get_snap_service().snap_line(
    m_parent_transform.map(start), m_parent_transform.map(end),
    is_constrained, is_mirrored, event.m_modifiers);
  auto global_start = ends.m_start;
  auto global_end = ends.m_end;
  auto is_half_pixel = !m_is_coordinate_snapped &&
    is_half_pixel_aligned(*node->get_shape());
  if(is_mirrored) {
    global_start = snap_to_pixels(global_start, is_half_pixel);
  }
  global_end = snap_to_pixels(global_end, is_half_pixel);
  start = inverse->map(global_start);
  end = inverse->map(global_end);
  if(is_horizontal) {
    end.m_y = start.m_y;
  }
  if(is_vertical) {
    end.m_x = start.m_x;
  }
  auto first = m_endpoint == 0 ? end : start;
  auto last = m_endpoint == 0 ? start : end;
  auto& editor = context.get_editor();
  if(m_is_applied) {
    editor.undo();
    m_is_applied = false;
  }
  node = document.find(m_line);
  if(!node || !node->get_shape()) {
    return;
  }
  auto header = node->m_header;
  auto shape = *node->get_shape();
  auto& transform = header.m_transform;
  if(transform.m_a == 1 && transform.m_b == 0 && transform.m_c == 0 &&
      transform.m_d == 1) {
    auto origin = Point(std::min(first.m_x, last.m_x),
      std::min(first.m_y, last.m_y));
    transform = make_translation(origin.m_x, origin.m_y);
    shape.m_geometry = LineShape(first - origin, last - origin);
  } else if(auto local = invert(transform)) {
    shape.m_geometry = LineShape(local->map(first), local->map(last));
  } else {
    return;
  }
  if(editor.execute(std::make_unique<InsertNodeCommand>("Drag Handle",
      node->m_parent, std::move(header), std::move(shape)))) {
    m_is_applied = true;
  }
}

void SelectionHandles::finish(ToolContext& context) {
  auto& editor = context.get_editor();
  if(is_transforming()) {
    if(m_gesture == Gesture::RESIZE && m_is_applied &&
        std::any_of(m_nodes.begin(), m_nodes.end(), [&] (const auto& id) {
          return is_artboard(context.get_document(), id);
        })) {
      editor.merge(std::make_unique<TransformCommand>(
        m_nodes, Matrix(), "Resize", TransformMode::SETTLE));
    }
    editor.get_history().release_layout();
    editor.get_history().seal();
    context.get_snap_service().end();
    if(m_memo) {
      m_memo->clear();
      m_memo.reset();
    }
  } else if(m_gesture == Gesture::RADIUS ||
      m_gesture == Gesture::POLYGON_RADIUS ||
      m_gesture == Gesture::STAR_RATIO) {
    editor.get_history().seal();
  }
  m_polygon = std::nullopt;
  m_gesture = Gesture::NONE;
  m_is_scroll_drag = false;
  m_radius_handles = std::nullopt;
  m_radii = std::nullopt;
  m_line = NodeId();
  m_nodes.clear();
}

void SelectionHandles::draw_box(const ToolContext& context,
    const SelectionBox& box, CanvasOverlay& overlay, bool has_handles) const {
  draw_outline(context, box, overlay);
  if(!has_handles) {
    return;
  }
  auto corners = to_view(context.get_view(), box.get_corners());
  auto layout = get_layout(context, box);
  auto frame = get_frame(corners);
  auto hover = find_hover(context);
  auto filled = std::optional<Handle>();
  if(m_is_overflowing && m_gesture == Gesture::NONE) {
    filled = get_adjust_handle(context.get_document(),
      context.get_editor().get_selection().get_nodes().front());
  }
  for(auto handle : HANDLES) {
    if(!layout.is_resizer(handle)) {
      continue;
    }
    if(layout.m_style == HandleStyle::SCROLL_GROUP) {
      if(m_gesture != Gesture::RESIZE || handle == m_handle) {
        add_scroll_handle(overlay, frame, handle, context.get_zoom());
      }
    } else {
      auto center = get_handle_center(context, box, handle);
      auto is_hovered = hover.m_gesture == Gesture::RESIZE &&
        hover.m_index == static_cast<std::size_t>(handle);
      auto stroke = SELECTION_COLOR;
      if(find_selected_instance(context)) {
        stroke = GRID_COLOR;
      }
      if(handle == filled) {
        stroke = OVERFLOW_COLOR;
      }
      auto fill = HANDLE_FILL;
      if(is_hovered) {
        fill = stroke;
      }
      add_handle(
        overlay, center, HandleLayout::HANDLE_OUTER_RADIUS, fill, stroke);
      if(handle == filled) {
        auto dot = OVERFLOW_COLOR;
        if(is_hovered) {
          dot = HANDLE_FILL;
        }
        add_handle(
          overlay, center, RADIUS_DOT_RADIUS, dot, Color(0, 0, 0, 0));
      }
    }
  }
}

void SelectionHandles::draw_dragged_radius(
    const ToolContext& context, CanvasOverlay& overlay) const {
  auto node = context.get_document().find(m_radius_handles->m_id);
  auto shape = node ? node->get_shape() : nullptr;
  auto rectangle =
    shape ? std::get_if<RectangleShape>(&shape->m_geometry) : nullptr;
  if(!rectangle) {
    return;
  }
  auto& rect = rectangle->m_bounds;
  auto radius = get_corner_radius(
    clamp_corner_radii(rectangle->m_radii, rect.get_size()), m_corner);
  auto& transform = m_radius_handles->m_transform;
  auto frame = get_frame(to_view(context.get_view(),
    SelectionBox(rect, transform).get_corners()));
  add_radius_handle(overlay, snap_radius_handle(frame, context.to_view(
    transform.map(get_corner_point(rect, m_corner) +
      get_inward(m_corner) * radius)), m_corner), true);
}

void SelectionHandles::draw_locked(const ToolContext& context,
    const SelectionBox& box, CanvasOverlay& overlay) const {
  auto corners = to_view(context.get_view(), box.get_corners());
  add_box_outline(overlay, inset_outline(corners), LOCKED_COLOR);
  auto layout = get_locked_handle_layout(get_size(corners));
  for(auto handle : HANDLES) {
    if(layout.is_resizer(handle)) {
      add_handle(overlay, get_handle_center(context, box, handle),
        LOCKED_HANDLE_RADIUS, LOCKED_COLOR, HANDLE_FILL);
    }
  }
  if(!find_badged(context).is_nil()) {
    add_lock_badge(overlay, get_view_point(context, box, Handle::TOP_LEFT));
  }
}

std::vector<NodeId> Rellu::get_movable_nodes(const ToolContext& context) {
  auto& document = context.get_document();
  auto nodes = get_top_level(
    document, context.get_editor().get_selection().get_nodes());
  std::erase_if(nodes, [&] (const auto& id) {
    return is_locked_node(document, id);
  });
  return nodes;
}

void Rellu::add_box_outline(CanvasOverlay& overlay,
    const std::array<Point, 4>& corners, Color color,
    const std::array<bool, 4>& dashes, const std::optional<Rect>& visible) {
  for(auto i = std::size_t(0); i != corners.size(); ++i) {
    auto start = corners[i];
    auto end = corners[(i + 1) % corners.size()];
    auto length = distance(start, end);
    if(length == 0) {
      continue;
    }
    if(dashes[i]) {
      add_dashed_line(overlay, start, end, color, visible);
      continue;
    }
    auto extension = (end - start) * (LINE_WIDTH / 2 / length);
    overlay.m_shapes.push_back(make_overlay_line(
      start - extension, end + extension, LINE_WIDTH, color));
  }
}

std::array<Point, 4> Rellu::inset_outline(
    const std::array<Point, 4>& corners) {
  auto frame = get_frame(corners);
  auto x = std::min(OUTLINE_INSET, frame.m_size.m_width / 2);
  auto y = std::min(OUTLINE_INSET, frame.m_size.m_height / 2);
  auto across = frame.m_across * x;
  auto down = frame.m_down * y;
  return std::array<Point, 4>({corners[0] + across + down,
    corners[1] - across + down, corners[2] - across - down,
    corners[3] + across - down});
}

void Rellu::add_dashed_line(CanvasOverlay& overlay, Point start, Point end,
    Color color, const std::optional<Rect>& visible) {
  auto length = distance(start, end);
  if(length == 0) {
    return;
  }
  auto span = get_dash_span(start, end, visible, DASH_OFFSET);
  if(!span) {
    return;
  }
  auto direction = (end - start) / length;
  for(auto offset = span->first; offset < span->second;
      offset += 2 * DASH_LENGTH) {
    overlay.m_shapes.push_back(make_overlay_line(start + direction * offset,
      start + direction * std::min(offset + DASH_LENGTH, length),
      LINE_WIDTH, color));
  }
}

void Rellu::add_viewport_line(CanvasOverlay& overlay, Point start, Point end,
    Color color, const std::optional<Rect>& visible) {
  auto length = distance(start, end);
  if(length == 0) {
    return;
  }
  auto span = get_dash_span(start, end, visible, 0);
  if(!span) {
    return;
  }
  auto direction = (end - start) / length;
  for(auto offset = span->first; offset < span->second;
      offset += 2 * DASH_LENGTH) {
    auto shape = make_overlay_line(start + direction * offset,
      start + direction * std::min(offset + DASH_LENGTH, length),
      LINE_WIDTH, color);
    shape.m_is_snapped = false;
    overlay.m_shapes.push_back(shape);
  }
}
void SelectionHandles::record_constraints(const ToolContext& context) {
  m_constrained.clear();
  auto& document = context.get_document();
  auto& measurer = context.get_text_measurer();
  auto record = [&] (const NodeId& id, Constraints constraints) {
    auto node = document.find(id);
    auto group = node ? node->get_group() : nullptr;
    m_constrained.push_back(Constrained(id, constraints,
      group && group->m_stack, get_cell_orientation(document, id)));
  };
  if(m_nodes.size() == 1) {
    auto& node = document.get(m_nodes.front());
    if(node.m_header.m_rotation != 0 || (node.get_artboard() &&
        !node.m_header.m_constraints.m_is_enabled) ||
        node.m_children.size() > MAXIMUM_CONSTRAINED) {
      return;
    }
    for(auto& child : node.m_children) {
      record(child, infer_constraints(document, child, measurer));
    }
    return;
  }
  if(m_nodes.size() > MAXIMUM_CONSTRAINED ||
      std::any_of(m_nodes.begin(), m_nodes.end(), [&] (const auto& id) {
        return is_artboard(document, id);
      })) {
    return;
  }
  auto frame =
    get_world_bounds(document, m_nodes, BoundsType::GEOMETRY, measurer);
  if(!frame) {
    return;
  }
  for(auto& id : m_nodes) {
    record(id, infer_constraints(document, id, *frame, measurer));
  }
}

void SelectionHandles::draw_constraints(
    const ToolContext& context, CanvasOverlay& overlay) const {
  if(m_constrained.empty()) {
    return;
  }
  auto& document = context.get_document();
  auto& measurer = context.get_text_measurer();
  auto& view = context.get_view();
  auto outer = m_nodes.size() == 1 ?
    get_world_bounds(document, m_nodes.front(), BoundsType::GEOMETRY,
      measurer) :
    get_world_bounds(document, m_nodes, BoundsType::GEOMETRY, measurer);
  if(!outer) {
    return;
  }
  auto frame = view.map(*outer);
  auto add_line = [&] (Point start, Point end) {
    if(std::abs(start.m_x - end.m_x) < 1 &&
        std::abs(start.m_y - end.m_y) < 1) {
      return;
    }
    overlay.m_shapes.push_back(
      make_overlay_line(start, end, LINE_WIDTH, CONSTRAINT_COLOR));
  };
  for(auto& constrained : m_constrained) {
    auto& constraints = constrained.m_constraints;
    auto is_constrained =
      constraints.m_is_enabled && has_any_pin(constraints);
    if(!is_constrained && !constrained.m_is_stack) {
      continue;
    }
    auto bounds = get_world_bounds(
      document, constrained.m_id, BoundsType::GEOMETRY, measurer);
    if(!bounds) {
      continue;
    }
    auto rect = view.map(*bounds);
    auto middle = std::round(rect.m_y + rect.m_height / 2) - 0.5;
    auto center = std::round(rect.m_x + rect.m_width / 2) - 0.5;
    auto is_row = constrained.m_cell == Orientation::HORIZONTAL;
    auto is_column = constrained.m_cell == Orientation::VERTICAL;
    auto is_flipped_x = m_resized.m_width < 0;
    auto is_flipped_y = m_resized.m_height < 0;
    auto left = is_flipped_x ? constraints.m_right : constraints.m_left;
    auto right = is_flipped_x ? constraints.m_left : constraints.m_right;
    auto top = is_flipped_y ? constraints.m_bottom : constraints.m_top;
    auto bottom = is_flipped_y ? constraints.m_top : constraints.m_bottom;
    if(left && !is_row) {
      add_line(Point(frame.m_x, middle), Point(rect.m_x, middle));
    }
    if(right && !is_row) {
      add_line(Point(frame.get_right(), middle), Point(rect.get_right(),
        middle));
    }
    if(top && !is_column) {
      add_line(Point(center, frame.m_y), Point(center, rect.m_y));
    }
    if(bottom && !is_column) {
      add_line(Point(center, frame.get_bottom()),
        Point(center, rect.get_bottom()));
    }
    if(is_constrained) {
      auto outline = OverlayShape();
      outline.m_center = rect.get_center();
      outline.m_size = rect.get_size();
      outline.m_stroke = CONSTRAINT_COLOR;
      outline.m_stroke_width = LINE_WIDTH;
      overlay.m_shapes.push_back(outline);
    }
  }
}
