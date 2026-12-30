#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <span>
#include <variant>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Geometry/Polyline.hpp"
#include "Rellu/Tools/PathPoints.hpp"

using namespace Rellu;

namespace {
  constexpr auto PATH_COLOR = make_color(38, 128, 235);
  constexpr auto WHITE = make_color(255, 255, 255);
  constexpr auto OVERLAP_TOLERANCE = 0.1;
  constexpr auto SYMMETRY_TOLERANCE = 1e-3;
  constexpr auto LINE_WIDTH = 1.0;
  constexpr auto FLATNESS = 0.25;

  bool is_locked(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    while(node) {
      if(node->m_header.m_is_locked) {
        return true;
      }
      if(node->m_parent.is_nil()) {
        return false;
      }
      node = document.find(node->m_parent);
    }
    return false;
  }

  Point get_handle(const Anchor& anchor, HandleSide side) {
    if(side == HandleSide::IN) {
      return anchor.m_in;
    }
    return anchor.m_out;
  }

  Matrix get_view_transform(
      const ToolContext& context, const EditablePath& path) {
    return context.get_view() * path.m_transform;
  }

  void draw_line(
      Point start, Point end, Color color, CanvasOverlay& overlay) {
    if(distance(start, end) != 0) {
      overlay.m_shapes.push_back(
        make_overlay_line(start, end, LINE_WIDTH, color));
    }
  }

  bool is_on_anchor(Point anchor, Point handle) {
    return std::abs(handle.m_x - anchor.m_x) <= PATH_HANDLE_SLOP &&
      std::abs(handle.m_y - anchor.m_y) <= PATH_HANDLE_SLOP;
  }

  void draw_handle(
      Point anchor, Point handle, bool is_hovered, CanvasOverlay& overlay) {
    if(is_on_anchor(anchor, handle)) {
      return;
    }
    draw_path_line(anchor, handle, overlay);
    overlay.m_shapes.push_back(OverlayShape(handle,
      Size(2 * PATH_HANDLE_RADIUS, 2 * PATH_HANDLE_RADIUS), 0,
      PATH_HANDLE_RADIUS, is_hovered ? PATH_COLOR : WHITE, PATH_COLOR,
      LINE_WIDTH));
  }
}

bool Rellu::is_point_editable(const Document& document, const NodeId& id) {
  auto node = document.find(id);
  if(!node || !node->m_header.m_is_visible || is_locked(document, id)) {
    return false;
  }
  auto shape = node->get_shape();
  return shape && !std::holds_alternative<CompoundShape>(shape->m_geometry);
}

std::optional<EditablePath> Rellu::load_path(
    const Document& document, const NodeId& id) {
  if(!is_point_editable(document, id)) {
    return std::nullopt;
  }
  auto& geometry = document.get(id).get_shape()->m_geometry;
  auto path = EditablePath();
  path.m_node = id;
  path.m_contours = to_contours(to_path(geometry));
  if(auto shape = std::get_if<PathShape>(&geometry)) {
    path.m_fill_rule = shape->m_fill_rule;
  }
  path.m_transform = get_world_transform(document, id);
  return path;
}

std::unique_ptr<SetPathCommand> Rellu::make_path_command(
    std::string label, const EditablePath& path) {
  return std::make_unique<SetPathCommand>(std::move(label), path.m_node,
    PathShape(Shared(to_path(path.m_contours, FillRule::NON_ZERO)),
      path.m_fill_rule));
}

std::unique_ptr<Command> Rellu::open_path(
    std::string label, EditablePath& path) {
  auto& contour = path.m_contours.back();
  auto& anchors = contour.m_anchors;
  auto start = anchors.front().m_point;
  contour.m_is_closed = false;
  anchors.front().m_in = start;
  while(anchors.size() > 2 &&
      std::abs(anchors.back().m_point.m_x - start.m_x) <= OVERLAP_TOLERANCE &&
      std::abs(anchors.back().m_point.m_y - start.m_y) <= OVERLAP_TOLERANCE) {
    anchors.pop_back();
  }
  anchors.back().m_out = anchors.back().m_point;
  auto alignment = StrokeEdit();
  alignment.m_alignment = StrokeAlignment::CENTER;
  auto commands = std::vector<std::unique_ptr<Command>>();
  commands.push_back(std::make_unique<SetStrokeCommand>(
    std::vector{path.m_node}, alignment));
  commands.push_back(make_path_command(label, path));
  return std::make_unique<CompositeCommand>(
    std::move(label), std::move(commands));
}

Anchor Rellu::get_anchor(const EditablePath& path, const AnchorIndex& index) {
  auto& anchor =
    path.m_contours[index.m_contour].m_anchors[index.m_anchor];
  return Anchor(path.m_transform.map(anchor.m_point),
    path.m_transform.map(anchor.m_in), path.m_transform.map(anchor.m_out));
}

std::optional<AnchorIndex> Rellu::find_anchor(const ToolContext& context,
    const EditablePath& path, Point position, double reach) {
  auto view = get_view_transform(context, path);
  auto nearest = std::optional<AnchorIndex>();
  auto nearest_distance = reach;
  for(auto i = std::size_t(0); i != path.m_contours.size(); ++i) {
    auto& anchors = path.m_contours[i].m_anchors;
    for(auto j = std::size_t(0); j != anchors.size(); ++j) {
      auto d = distance(view.map(anchors[j].m_point), position);
      if(d <= nearest_distance) {
        nearest = AnchorIndex(i, j);
        nearest_distance = d;
      }
    }
  }
  return nearest;
}

std::optional<HandleIndex> Rellu::find_handle(const ToolContext& context,
    const EditablePath& path, const std::vector<AnchorIndex>& anchors,
    Point position, double reach) {
  auto view = get_view_transform(context, path);
  auto nearest = std::optional<HandleIndex>();
  auto nearest_distance = reach;
  for(auto& index : anchors) {
    if(index.m_contour >= path.m_contours.size() || index.m_anchor >=
        path.m_contours[index.m_contour].m_anchors.size()) {
      continue;
    }
    auto& anchor =
      path.m_contours[index.m_contour].m_anchors[index.m_anchor];
    for(auto side : {HandleSide::IN, HandleSide::OUT}) {
      auto handle = view.map(get_handle(anchor, side));
      if(is_on_anchor(view.map(anchor.m_point), handle)) {
        continue;
      }
      auto d = distance(handle, position);
      if(d <= nearest_distance) {
        nearest = HandleIndex(index, side);
        nearest_distance = d;
      }
    }
  }
  return nearest;
}

std::optional<SegmentPosition> Rellu::find_segment(const ToolContext& context,
    const EditablePath& path, Point position, double reach) {
  auto view = get_view_transform(context, path);
  auto nearest = std::optional<SegmentPosition>();
  auto nearest_distance = reach;
  for(auto i = std::size_t(0); i != path.m_contours.size(); ++i) {
    auto contour = transform(path.m_contours[i], view);
    if(auto found = find_nearest(contour, position)) {
      auto d = distance(found->m_point, position);
      if(d <= nearest_distance) {
        nearest = SegmentPosition(i, *found);
        nearest_distance = d;
      }
    }
  }
  return nearest;
}

bool Rellu::is_symmetric(const Anchor& anchor) {
  if(!is_smooth(anchor)) {
    return false;
  }
  auto in = distance(anchor.m_point, anchor.m_in);
  auto out = distance(anchor.m_point, anchor.m_out);
  return std::abs(in - out) <= SYMMETRY_TOLERANCE * std::max(in, out);
}

void Rellu::move_handle(
    Anchor& anchor, HandleSide side, Point point, bool is_linked) {
  auto& handle = side == HandleSide::IN ? anchor.m_in : anchor.m_out;
  handle = point;
  if(is_linked) {
    auto& opposite = side == HandleSide::IN ? anchor.m_out : anchor.m_in;
    opposite = anchor.m_point * 2 - point;
  }
}

Point Rellu::constrain_to_45_degrees(Point delta) {
  if(delta == Point(0, 0)) {
    return delta;
  }
  auto step = std::numbers::pi / 4;
  auto index = std::round(std::atan2(delta.m_y, delta.m_x) / step);
  auto direction = Point(std::cos(index * step), std::sin(index * step));
  if(std::abs(direction.m_x) < 1e-12) {
    direction.m_x = 0;
  }
  if(std::abs(direction.m_y) < 1e-12) {
    direction.m_y = 0;
  }
  return direction * dot(delta, direction);
}

void Rellu::draw_path_outline(
    const Path& path, Color color, CanvasOverlay& overlay) {
  for(auto& polyline : flatten(path, FLATNESS)) {
    auto& points = polyline.m_points;
    for(auto i = std::size_t(1); i < points.size(); ++i) {
      draw_line(points[i - 1], points[i], color, overlay);
    }
    if(polyline.m_is_closed && points.size() > 1) {
      draw_line(points.back(), points.front(), color, overlay);
    }
  }
}

void Rellu::draw_path(const ToolContext& context, const EditablePath& path,
    const std::vector<AnchorIndex>& selection,
    const std::vector<AnchorIndex>& handles,
    const std::optional<Point>& hover, double reach,
    const std::optional<HandleIndex>& selected_handle,
    CanvasOverlay& overlay) {
  auto view = get_view_transform(context, path);
  auto contours = std::vector<Contour>();
  for(auto& contour : path.m_contours) {
    contours.push_back(transform(contour, view));
  }
  draw_path_outline(
    to_path(contours, path.m_fill_rule), PATH_COLOR, overlay);
  auto hovered_handle = std::optional<HandleIndex>();
  auto hovered_anchor = std::optional<AnchorIndex>();
  if(hover) {
    hovered_handle = find_handle(context, path, handles, *hover, reach);
    if(!hovered_handle) {
      hovered_anchor = find_anchor(context, path, *hover, reach);
    }
  }
  for(auto& index : handles) {
    if(index.m_contour >= contours.size() ||
        index.m_anchor >= contours[index.m_contour].m_anchors.size()) {
      continue;
    }
    auto& anchor = contours[index.m_contour].m_anchors[index.m_anchor];
    for(auto side : {HandleSide::IN, HandleSide::OUT}) {
      draw_handle(anchor.m_point, get_handle(anchor, side),
        hovered_handle == HandleIndex(index, side) ||
          selected_handle == HandleIndex(index, side), overlay);
    }
  }
  for(auto i = std::size_t(0); i != contours.size(); ++i) {
    auto& anchors = contours[i].m_anchors;
    for(auto j = std::size_t(0); j != anchors.size(); ++j) {
      auto index = AnchorIndex(i, j);
      auto is_selected = hovered_anchor == index ||
        (std::find(selection.begin(), selection.end(), index) !=
          selection.end() && (!selected_handle ||
            selected_handle->m_anchor != index));
      draw_path_anchor(anchors[j].m_point, is_selected, overlay);
    }
  }
}

void Rellu::draw_new_anchor(
    Point point, double radius, CanvasOverlay& overlay) {
  radius = std::max(radius, PATH_ANCHOR_RADIUS);
  overlay.m_shapes.push_back(OverlayShape(point, Size(2 * radius,
    2 * radius), 0, radius, PATH_COLOR, PATH_COLOR, LINE_WIDTH));
}

void Rellu::draw_path_anchor(
    Point point, bool is_selected, CanvasOverlay& overlay) {
  overlay.m_shapes.push_back(OverlayShape(point, Size(2 * PATH_ANCHOR_RADIUS,
    2 * PATH_ANCHOR_RADIUS), 0, PATH_ANCHOR_RADIUS,
    is_selected ? PATH_COLOR : WHITE, PATH_COLOR, LINE_WIDTH));
}

void Rellu::draw_path_line(Point start, Point end, CanvasOverlay& overlay) {
  draw_line(start, end, PATH_COLOR, overlay);
}

void Rellu::draw_path_curve(
    const Anchor& anchor, const Anchor& end, CanvasOverlay& overlay) {
  auto contour = Contour();
  contour.m_anchors.push_back(anchor);
  contour.m_anchors.push_back(end);
  draw_path_outline(to_path(std::span(&contour, 1), FillRule::NON_ZERO),
    PATH_COLOR, overlay);
}
