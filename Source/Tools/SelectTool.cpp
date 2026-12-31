#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>
#include "Rellu/Commands/ComponentCommands.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Hierarchy.hpp"
#include "Rellu/Commands/Locks.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/PropertyCommands.hpp"
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Commands/StackCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/TransformCommands.hpp"
#include "Rellu/Geometry/Polyline.hpp"
#include "Rellu/Model/ReferenceResolution.hpp"
#include "Rellu/Model/ShapeGeometry.hpp"
#include "Rellu/Tools/ImageEditTool.hpp"
#include "Rellu/Tools/PathPoints.hpp"
#include "Rellu/Tools/SelectTool.hpp"
#include "Rellu/Tools/TextTool.hpp"

using namespace Rellu;

namespace {
  constexpr auto SELECTION_COLOR = make_color(38, 128, 235);
  constexpr auto CONTEXT_COLOR = make_color(38, 128, 235, 0.2);
  constexpr auto GRID_CONTEXT_COLOR = make_color(30, 203, 64, 0.2);
  constexpr auto LOCKED_CONTEXT_COLOR = make_color(162, 162, 162, 0.3);
  constexpr auto CONTENT_COLOR = make_color(38, 128, 235, 0.5);
  constexpr auto COMPONENT_CONTENT_COLOR = make_color(30, 203, 64, 0.5);
  constexpr auto CONTEXT_WIDTH = 4.0;
  constexpr auto MINIMUM_NUDGED_SIZE = 0.5;
  constexpr auto INNER_HOVER_COLOR = make_color(38, 128, 235, 0.36);
  constexpr auto LOCKED_HOVER_COLOR = make_color(162, 162, 162);
  constexpr auto MARQUEE_FILL = make_color(38, 128, 235, 0.2);
  constexpr auto MARQUEE_STROKE = make_color(255, 255, 255);
  constexpr auto LINE_WIDTH = 1.0;
  constexpr auto OUTLINE_FLATNESS = 0.2;
  constexpr auto MAXIMUM_OUTLINE_SEGMENTS = std::size_t(4096);
  constexpr auto PREVIEW_STROKE = make_color(255, 0, 255, 0.6);
  constexpr auto PREVIEW_FILL = make_color(255, 0, 255, 0.02);
  constexpr auto DUPLICATE_COLOR = make_color(255, 74, 225);
  constexpr auto DUPLICATE_LINE_WIDTH = 3.0;

  void add_preview_box(
      CanvasOverlay& overlay, const Matrix& matrix, const Rect& rect) {
    auto origin = matrix.map(rect.get_top_left());
    auto right = matrix.map(Point(rect.get_right(), rect.get_top()));
    auto bottom = matrix.map(Point(rect.get_left(), rect.get_bottom()));
    auto shape = OverlayShape();
    shape.m_center = matrix.map(rect.get_center());
    shape.m_size = Size(distance(origin, right), distance(origin, bottom));
    shape.m_angle =
      std::atan2(right.m_y - origin.m_y, right.m_x - origin.m_x);
    shape.m_fill = PREVIEW_FILL;
    shape.m_stroke = PREVIEW_STROKE;
    shape.m_stroke_width = LINE_WIDTH;
    overlay.m_shapes.push_back(shape);
  }

  class DragCopyCommand : public Command {
    public:
      explicit DragCopyCommand(std::vector<NodeId> nodes)
        : m_duplicate(std::move(nodes)) {}

      std::string get_label() const override {
        return "Move Object";
      }

      void apply(const Document& document, Transaction& transaction) override {
        m_duplicate.apply(document, transaction);
      }

      bool merge(const Command& command) override {
        auto translation = dynamic_cast<const TranslateCommand*>(&command);
        return translation &&
          translation->get_nodes() == m_duplicate.get_copies();
      }

      std::optional<std::vector<NodeId>> get_selection() const override {
        return m_duplicate.get_selection();
      }

      std::vector<NodeId> get_kept_interiors() const override {
        return m_duplicate.get_kept_interiors();
      }

      bool is_selection_edit() const override {
        return false;
      }

    private:
      DuplicateCommand m_duplicate;
  };

  std::vector<NodeId> get_symmetric_difference(
      const std::vector<NodeId>& left, const std::vector<NodeId>& right) {
    auto result = std::vector<NodeId>();
    auto counts = std::unordered_map<NodeId, int>();
    for(auto list : {&left, &right}) {
      auto seen = std::unordered_set<NodeId>(list->begin(), list->end());
      for(auto& id : seen) {
        ++counts[id];
      }
    }
    auto added = std::unordered_set<NodeId>();
    for(auto list : {&left, &right}) {
      for(auto& id : *list) {
        if(counts[id] == 1 && added.insert(id).second) {
          result.push_back(id);
        }
      }
    }
    return result;
  }

  bool is_shift(Qt::KeyboardModifiers modifiers) {
    return modifiers.testFlag(Qt::ShiftModifier);
  }

  bool is_alt(Qt::KeyboardModifiers modifiers) {
    return modifiers.testFlag(Qt::AltModifier);
  }

  bool is_control(Qt::KeyboardModifiers modifiers) {
    return modifiers.testFlag(Qt::ControlModifier);
  }

  bool is_artboard(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    return node && node->get_artboard();
  }

  bool is_scroll_group(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    auto group = node ? node->get_group() : nullptr;
    return group && group->m_scroll_group;
  }

  bool has_visible_leaf(const Document& document, const NodeId& id) {
    for(auto& child : document.get(id).m_children) {
      auto& node = document.get(child);
      if(!node.m_header.m_is_visible) {
        continue;
      } else if(!node.get_group() || has_visible_leaf(document, child)) {
        return true;
      }
    }
    return false;
  }

  std::optional<Margins> find_content_padding(
      const Document& document, const NodeId& id) {
    auto group = document.get(id).get_group();
    if(group && group->m_stack) {
      return get_padding(document, id).value_or(Margins());
    } else if(group && group->m_padding &&
        group->m_padding->m_is_content_aware) {
      return group->m_padding->m_padding;
    }
    return std::nullopt;
  }

  Rect shrink(const Rect& rect, const Margins& margins) {
    auto left = std::max(margins.m_left, 0.0);
    auto top = std::max(margins.m_top, 0.0);
    return Rect(rect.m_x + left, rect.m_y + top,
      std::max(rect.m_width - left - std::max(margins.m_right, 0.0), 0.0),
      std::max(rect.m_height - top - std::max(margins.m_bottom, 0.0), 0.0));
  }

  void add_context_outline(CanvasOverlay& overlay,
      const std::array<Point, 4>& corners, Color color) {
    auto orientation = 1.0;
    if(cross(corners[1] - corners[0], corners[3] - corners[0]) < 0) {
      orientation = -1;
    }
    for(auto i = std::size_t(0); i != corners.size(); ++i) {
      auto start = corners[i];
      auto end = corners[(i + 1) % corners.size()];
      auto length = distance(start, end);
      if(length == 0) {
        continue;
      }
      auto along = (end - start) / length;
      if(i % 2 == 0) {
        start = start - along * CONTEXT_WIDTH;
        end = end + along * CONTEXT_WIDTH;
      }
      auto offset =
        Point(along.m_y, -along.m_x) * (orientation * CONTEXT_WIDTH / 2);
      overlay.m_shapes.push_back(make_overlay_line(
        start + offset, end + offset, CONTEXT_WIDTH, color));
    }
  }

  std::string get_resize_nudge_label(Point direction) {
    if(direction.m_x < 0) {
      return "Resize Nudge Left";
    } else if(direction.m_x > 0) {
      return "Resize Nudge Right";
    } else if(direction.m_y < 0) {
      return "Resize Nudge Up";
    }
    return "Resize Nudge Down";
  }

  double get_sign(double value) {
    if(value < 0) {
      return -1;
    } else if(value > 0) {
      return 1;
    }
    return 0;
  }

  std::unique_ptr<Command> make_nudge_resize(const Document& document,
      const NodeId& id, Point step, const std::string& label,
      const TextMeasurer& measurer) {
    auto node = document.find(id);
    auto local =
      get_local_bounds(document, id, BoundsType::GEOMETRY, measurer);
    auto world = get_world_transform(document, id);
    auto inverse = invert(world);
    if(!node || !local || !inverse) {
      return nullptr;
    }
    auto sign = get_sign(step.m_x + step.m_y);
    auto magnitude = std::abs(step.m_x + step.m_y);
    auto rendered = find_rendered_header(document, id);
    auto& lock =
      (rendered ? *rendered : node->m_header).m_aspect_lock;
    auto is_locked = lock && lock->m_width > 0 && lock->m_height > 0;
    auto angle = std::atan2(world.m_b, world.m_a);
    auto diff = Point(0, 0);
    if(is_locked) {
      auto ratio = lock->m_width / lock->m_height;
      auto turned = step;
      if(std::abs(std::cos(angle)) <= std::abs(std::sin(angle))) {
        std::swap(turned.m_x, turned.m_y);
      }
      auto width = local->m_width + turned.m_x;
      auto height = width / ratio;
      if(turned.m_x == 0) {
        height = local->m_height + turned.m_y;
        width = height * ratio;
      }
      diff = Point(std::round(width - local->m_width),
        std::round(height - local->m_height));
    } else {
      auto moved = inverse->map(step) - inverse->map(Point(0, 0));
      if(std::abs(moved.m_x) > std::abs(moved.m_y)) {
        diff = Point(get_sign(moved.m_x) * magnitude, 0);
      } else {
        diff = Point(0, get_sign(moved.m_y) * magnitude);
      }
    }
    auto minimum = MINIMUM_NUDGED_SIZE;
    if(auto shape = node->get_shape();
        shape && std::holds_alternative<LineShape>(shape->m_geometry)) {
      minimum = 0;
    }
    auto resized = Rect(local->m_x, local->m_y,
      std::max(local->m_width + sign * std::abs(diff.m_x), minimum),
      std::max(local->m_height + sign * std::abs(diff.m_y), minimum));
    if(is_locked) {
      auto degrees = angle * 180 / std::numbers::pi;
      if(degrees < 0) {
        degrees += 360;
      }
      if(degrees >= 45 && degrees < 135) {
        resized.m_y -= diff.m_y;
      } else if(degrees >= 135 && degrees < 225) {
        resized.m_x -= diff.m_x;
        resized.m_y -= diff.m_y;
      } else if(degrees >= 225 && degrees < 315) {
        resized.m_x -= diff.m_x;
      }
    } else if(get_sign(diff.m_x + diff.m_y) != sign) {
      resized.m_x += diff.m_x;
      resized.m_y += diff.m_y;
    }
    return std::make_unique<TransformCommand>(std::vector{id},
      world * make_rect_mapping(*local, resized) * *inverse, label,
      TransformMode::RESIZE, ResizeRule::RESPONSIVE, measurer);
  }

  bool is_on_outline(
      const ToolContext& context, const NodeId& id, Point position) {
    auto path = load_path(context.get_document(), id);
    if(!path) {
      return false;
    }
    auto& shape =
      *find_rendered_node(context.get_document(), id)->get_shape();
    auto reach = SelectTool::HIT_TOLERANCE;
    auto& stroke = shape.m_style.m_stroke;
    if(stroke && stroke->m_is_enabled) {
      auto width = stroke->m_width;
      if(stroke->m_alignment == StrokeAlignment::CENTER) {
        width /= 2;
      }
      reach += width * context.get_zoom();
    } else if(!std::holds_alternative<PathShape>(shape.m_geometry)) {
      return false;
    }
    return static_cast<bool>(find_segment(context, *path, position, reach));
  }

  std::string get_nudge_label(Point direction) {
    if(direction.m_x < 0) {
      return "Nudge Left";
    } else if(direction.m_x > 0) {
      return "Nudge Right";
    } else if(direction.m_y < 0) {
      return "Nudge Up";
    }
    return "Nudge Down";
  }

  NodeId find_selected_ancestor(
      const Document& document, const Selection& selection, const NodeId& id) {
    auto node = document.find(id);
    while(node && !node->m_parent.is_nil()) {
      if(selection.contains(node->m_parent)) {
        return node->m_parent;
      }
      node = document.find(node->m_parent);
    }
    return NodeId();
  }

  bool is_kept(const Document& document, const Selection& selection,
      const NodeId& hit, const NodeId& target) {
    auto current = hit;
    while(auto node = document.find(current)) {
      if(selection.contains(current)) {
        return true;
      } else if(current == target) {
        return false;
      }
      current = node->m_parent;
    }
    return false;
  }

  bool is_stacked(const Document& document, const NodeId& id, Point axis) {
    auto node = document.find(id);
    auto parent = node ? document.find(node->m_parent) : nullptr;
    auto group = parent ? parent->get_group() : nullptr;
    if(!group || !group->m_stack) {
      return false;
    }
    auto is_horizontal =
      group->m_stack->m_orientation == Orientation::HORIZONTAL;
    if(is_horizontal != (axis.m_x != 0)) {
      return false;
    }
    auto items = get_stack_items(document, parent->get_id());
    return std::find(items.begin(), items.end(), id) != items.end();
  }

  Point get_cross_offset(const Document& document,
      const std::vector<NodeId>& nodes, Point delta) {
    if(nodes.empty()) {
      return Point(0, 0);
    }
    auto parent = document.get(nodes.front()).m_parent;
    auto container = document.find(parent);
    auto group = container ? container->get_group() : nullptr;
    if(!group || !group->m_stack) {
      return Point(0, 0);
    }
    auto items = get_stack_items(document, parent);
    for(auto& id : nodes) {
      if(document.get(id).m_parent != parent ||
          std::find(items.begin(), items.end(), id) == items.end()) {
        return Point(0, 0);
      }
    }
    auto world = get_world_transform(document, parent);
    auto axis = Point(world.m_c, world.m_d);
    if(group->m_stack->m_orientation == Orientation::HORIZONTAL) {
      axis = Point(world.m_a, world.m_b);
    }
    auto length = std::hypot(axis.m_x, axis.m_y);
    if(length == 0) {
      return Point(0, 0);
    }
    axis = Point(axis.m_x / length, axis.m_y / length);
    auto along = delta.m_x * axis.m_x + delta.m_y * axis.m_y;
    return Point(delta.m_x - along * axis.m_x, delta.m_y - along * axis.m_y);
  }

  NodeId find_clipped_hit(
      const ToolContext& context, Point point, double tolerance) {
    auto& document = context.get_document();
    auto& editor = context.get_editor();
    auto& hit_tester = context.get_hit_tester();
    auto test = [&] (const NodeId& id) {
      auto artboard = find_artboard(document, id);
      if(artboard.is_nil() || artboard == id ||
          document.get(artboard).get_artboard()->m_frame.contains(point)) {
        return NodeId();
      }
      return hit_tester.hit_within(id, point, tolerance, true);
    };
    auto test_children = [&] (const NodeId& id) {
      auto& children = document.get(id).m_children;
      for(auto i = children.rbegin(); i != children.rend(); ++i) {
        if(auto hit = test(*i); !hit.is_nil()) {
          return hit;
        }
      }
      return NodeId();
    };
    auto& container = editor.get_context().get_container();
    if(document.find(container)) {
      if(auto hit = test_children(container); !hit.is_nil()) {
        return hit;
      }
    }
    auto& nodes = editor.get_selection().get_nodes();
    for(auto& id : nodes) {
      if(auto hit = test(id); !hit.is_nil()) {
        return hit;
      }
    }
    for(auto& id : nodes) {
      auto artboard = find_artboard(document, id);
      if(!artboard.is_nil() && artboard != id) {
        if(auto hit = test_children(artboard); !hit.is_nil()) {
          return hit;
        }
      }
    }
    return NodeId();
  }

  NodeId find_hit(const ToolContext& context, Point point) {
    auto tolerance = SelectTool::HIT_TOLERANCE / context.get_zoom();
    auto& document = context.get_document();
    auto hit = context.get_hit_tester().hit(point, tolerance, true);
    auto clipped = find_clipped_hit(context, point, tolerance);
    if(clipped.is_nil() || (!hit.is_nil() &&
        find_artboard(document, hit) == find_artboard(document, clipped))) {
      return hit;
    }
    return clipped;
  }

  NodeId cycle_hit(const ToolContext& context, Point point, const NodeId& hit) {
    auto& document = context.get_document();
    auto& nodes = context.get_editor().get_selection().get_nodes();
    if(hit.is_nil() || nodes.size() != 1) {
      return hit;
    }
    auto bounds = get_world_bounds(document, nodes.front(),
      BoundsType::GEOMETRY, context.get_text_measurer());
    if(!bounds || point.m_x < bounds->get_left() ||
        point.m_x > bounds->get_right() || point.m_y < bounds->get_top() ||
        point.m_y > bounds->get_bottom()) {
      return hit;
    }
    auto hits = context.get_hit_tester().hit_all(
      point, SelectTool::HIT_TOLERANCE / context.get_zoom(), true);
    if(hits.size() <= 1) {
      return hit;
    }
    auto i = std::find(hits.begin(), hits.end(), nodes.front());
    if(i == hits.end() || std::next(i) == hits.end()) {
      return hits.front();
    }
    return *std::next(i);
  }

  NodeId find_inner_hover(
      const Document& document, const NodeId& hover, const NodeId& hit) {
    auto node = document.find(hover);
    if(!node || !node->get_group()) {
      return NodeId();
    }
    auto is_grid = is_repeat_grid(document, hover);
    auto current = hit;
    auto previous = NodeId();
    while(auto ancestor = document.find(current)) {
      if(ancestor->m_parent == hover) {
        if(is_grid) {
          return previous;
        }
        return current;
      }
      previous = current;
      current = ancestor->m_parent;
    }
    return NodeId();
  }

  Rect make_rect(Point first, Point second) {
    auto left = std::min(first.m_x, second.m_x);
    auto top = std::min(first.m_y, second.m_y);
    return Rect(left, top, std::max(first.m_x, second.m_x) - left,
      std::max(first.m_y, second.m_y) - top);
  }

  bool is_inside(const std::array<Point, 4>& quad, Point point) {
    auto sign = 0.0;
    for(auto i = std::size_t(0); i != quad.size(); ++i) {
      auto edge = quad[(i + 1) % quad.size()] - quad[i];
      auto side = cross(edge, point - quad[i]);
      if(side == 0) {
        continue;
      }
      if(sign == 0) {
        sign = side;
      } else if((side > 0) != (sign > 0)) {
        return false;
      }
    }
    return true;
  }

  std::array<Point, 4> to_view(
      const Matrix& view, const std::array<Point, 4>& corners) {
    return std::array<Point, 4>({view.map(corners[0]), view.map(corners[1]),
      view.map(corners[2]), view.map(corners[3])});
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

  bool is_turned(const Document& document, const NodeId& id) {
    auto world = get_world_transform(document, id);
    auto degrees = std::atan2(world.m_b, world.m_a) * 180 / std::numbers::pi;
    auto remainder = std::fmod(std::abs(degrees), 90.0);
    return remainder > 1e-6 && 90 - remainder > 1e-6;
  }

  bool has_geometry(const Document& document, const NodeId& id,
      auto is_kind) {
    auto node = document.find(id);
    auto shape = node ? node->get_shape() : nullptr;
    return shape && is_kind(shape->m_geometry);
  }

  bool is_line(const Document& document, const NodeId& id) {
    return has_geometry(document, id, [] (const auto& geometry) {
      return std::holds_alternative<LineShape>(geometry);
    });
  }

  bool is_outlined_target(const Document& document, const NodeId& id) {
    return is_turned(document, id) || is_line(document, id) ||
      is_locked_node(document, id) ||
      has_geometry(document, id, [] (const auto& geometry) {
        return std::holds_alternative<EllipseShape>(geometry) ||
          std::holds_alternative<PathShape>(geometry);
      });
  }

  bool is_outlined_selection(const Document& document,
      const std::vector<NodeId>& nodes, const TextMeasurer& measurer) {
    if(nodes.size() == 1) {
      return is_turned(document, nodes.front()) ||
        is_line(document, nodes.front());
    }
    auto locked = std::vector<NodeId>();
    auto editable = std::vector<NodeId>();
    for(auto& id : nodes) {
      if(is_locked_node(document, id)) {
        locked.push_back(id);
      } else {
        editable.push_back(id);
      }
    }
    if(locked.empty()) {
      return false;
    }
    auto outer =
      get_world_bounds(document, editable, BoundsType::GEOMETRY, measurer);
    auto inner =
      get_world_bounds(document, locked, BoundsType::GEOMETRY, measurer);
    return !outer || !inner || inner->get_left() < outer->get_left() ||
      inner->get_right() > outer->get_right() ||
      inner->get_top() < outer->get_top() ||
      inner->get_bottom() > outer->get_bottom();
  }

  void measure(ToolContext& context, const std::optional<SelectionBox>& box,
      NodeId target, Qt::KeyboardModifiers modifiers) {
    auto& service = context.get_snap_service();
    auto& document = context.get_document();
    auto& measurer = context.get_text_measurer();
    auto& selection = context.get_editor().get_selection();
    if(!box || !is_alt(modifiers) || selection.is_empty()) {
      service.measure(std::nullopt, Rect());
      return;
    }
    if(target.is_nil() || selection.contains(target)) {
      target = find_artboard(document, selection.get_nodes().front());
    }
    if(target.is_nil() || selection.contains(target)) {
      service.measure(std::nullopt, Rect());
      return;
    }
    auto bounds =
      get_world_bounds(document, target, BoundsType::GEOMETRY, measurer);
    if(!bounds) {
      service.measure(std::nullopt, Rect());
      return;
    }
    auto measured = box->m_transform.map(box->m_rect);
    auto outlines = std::vector<Rect>();
    if(is_outlined_selection(document, selection.get_nodes(), measurer)) {
      outlines.push_back(measured);
    }
    if(is_outlined_target(document, target)) {
      outlines.push_back(*bounds);
    }
    service.measure(measured, *bounds, outlines);
  }

  std::optional<Path> get_outline(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    auto shape = node ? node->get_shape() : nullptr;
    if(!shape) {
      return std::nullopt;
    }
    auto world = get_world_transform(document, id);
    if(auto compound = std::get_if<CompoundShape>(&shape->m_geometry)) {
      return transform(*compound->m_path, world);
    }
    return transform(to_path(shape->m_geometry), world);
  }

  bool add_path_outline(CanvasOverlay& overlay, const Path& path,
      const Matrix& view, Color color) {
    auto polylines = flatten(transform(path, view), OUTLINE_FLATNESS);
    auto count = std::size_t(0);
    for(auto& polyline : polylines) {
      count += polyline.m_points.size();
    }
    if(count > MAXIMUM_OUTLINE_SEGMENTS) {
      return false;
    }
    auto add = [&] (Point start, Point end) {
      auto length = distance(start, end);
      if(length == 0) {
        return;
      }
      auto extension = (end - start) * (LINE_WIDTH / 2 / length);
      overlay.m_shapes.push_back(make_overlay_line(
        start - extension, end + extension, LINE_WIDTH, color));
    };
    for(auto& polyline : polylines) {
      auto& points = polyline.m_points;
      for(auto i = std::size_t(1); i < points.size(); ++i) {
        add(points[i - 1], points[i]);
      }
      if(polyline.m_is_closed && points.size() > 2) {
        add(points.back(), points.front());
      }
    }
    return true;
  }
}

SelectTool::SelectTool()
  : m_gesture(Gesture::NONE),
    m_press(0, 0),
    m_press_document(0, 0),
    m_pointer(0, 0),
    m_is_marquee_pending(false),
    m_delta(0, 0),
    m_is_applied(false),
    m_drag_depth(0),
    m_is_copied(false),
    m_marquee(0, 0, 0, 0),
    m_is_nudging(false),
    m_nudge_count(0),
    m_token(std::make_shared<int>(0)) {}

void SelectTool::press(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton) {
    return;
  }
  if(m_gesture != Gesture::NONE) {
    finish(context);
  }
  m_is_nudging = false;
  auto& editor = context.get_editor();
  auto& selection = editor.get_selection();
  auto& edit = editor.get_context();
  auto& document = context.get_document();
  auto modifiers = event.m_modifiers;
  m_press = event.m_position;
  m_press_document = context.to_document(m_press);
  m_clicked = NodeId();
  m_removed = NodeId();
  m_locked_origin = NodeId();
  m_is_marquee_pending = false;
  m_is_applied = false;
  context.get_snap_service().measure(std::nullopt, Rect());
  m_badge = m_handles.find_lock_badge(context, m_press);
  if(!m_badge.is_nil()) {
    m_gesture = Gesture::BADGE;
    return;
  }
  if(!is_control(modifiers)) {
    auto is_grid = !m_layout_handles.get_grid(context).is_nil();
    if(is_grid && m_handles.press(context, event)) {
      m_gesture = Gesture::HANDLE;
      return;
    } else if(m_layout_handles.press(context, event,
        static_cast<bool>(m_handles.hover(context, event.m_position)))) {
      m_gesture = Gesture::LAYOUT;
      return;
    } else if(!is_grid && m_handles.press(context, event)) {
      m_gesture = Gesture::HANDLE;
      return;
    }
  }
  if(m_viewport.press(context, event)) {
    m_gesture = Gesture::VIEWPORT;
    if(auto cursor = m_viewport.hover(context, event.m_position)) {
      m_cursor = *cursor;
    }
    return;
  }
  if(m_guides.press(context, event)) {
    m_gesture = Gesture::GUIDE;
    if(auto cursor = m_guides.hover(context, event.m_position)) {
      m_cursor = *cursor;
    }
    return;
  }
  auto select = [&] (const NodeId& target, const NodeId& hit) {
    auto& nodes = selection.get_nodes();
    auto artboard = find_artboard(document, hit);
    if(is_shift(modifiers)) {
      if(selection.contains(target)) {
        m_removed = target;
      } else {
        m_removed = find_selected_ancestor(document, selection, target);
        if(m_removed.is_nil()) {
          selection.add(target);
          edit.enclose(selection.get_nodes());
        }
      }
    } else if(!is_kept(document, selection, hit, target)) {
      if(nodes.size() > 1 && artboard != hit &&
          selection.contains(artboard)) {
        if(std::all_of(nodes.begin(), nodes.end(), [&] (const auto& id) {
            return is_artboard(document, id);
          })) {
          m_clicked = target;
        }
      } else {
        selection.select(target);
      }
    }
    m_gesture = Gesture::PENDING;
  };
  auto title = context.get_titles().find(m_press);
  if(!title.is_nil()) {
    while(!edit.get_container().is_nil()) {
      edit.exit();
    }
    select(title, title);
    return;
  }
  auto& labels = context.get_flow_labels();
  if(auto artboard = labels.find(context, m_press); !artboard.is_nil()) {
    labels.focus(context, artboard);
    m_gesture = Gesture::PENDING;
    return;
  }
  auto hit = find_hit(context, m_press_document);
  auto background = NodeId();
  if(!hit.is_nil() && is_artboard(document, hit)) {
    background = hit;
    hit = NodeId();
  }
  auto stashed = selection.get_nodes();
  if(!hit.is_nil()) {
    if(is_control(modifiers)) {
      hit = cycle_hit(context, m_press_document, hit);
    }
    auto target = resolve_target(context, hit, modifiers, true);
    if(!target.is_nil()) {
      select(target, hit);
      if(!is_locked_node(document, target) || is_alt(modifiers)) {
        return;
      }
      m_locked_origin = target;
    }
  }
  m_gesture = Gesture::PENDING;
  m_is_marquee_pending = true;
  m_stashed = std::move(stashed);
  if(!m_stashed.empty() && std::all_of(m_stashed.begin(), m_stashed.end(),
      [&] (const auto& id) {
        return is_artboard(document, id);
      })) {
    m_stashed_artboards = m_stashed;
    m_stashed.clear();
    m_previous_selection.clear();
    m_previous_artboards.clear();
  } else {
    m_stashed_artboards.clear();
  }
  if(!edit.get_container().is_nil()) {
    auto box = get_selection_box(document,
      std::vector{edit.get_container()}, context.get_text_measurer());
    if(!box || !is_inside(box->get_corners(), m_press_document)) {
      while(!edit.get_container().is_nil()) {
        edit.exit();
      }
    }
  }
  m_scope = edit.get_container();
  if(!background.is_nil()) {
    edit.set_artboard(background);
  }
  if(!is_shift(modifiers) && m_locked_origin.is_nil()) {
    selection.clear();
  }
}

void SelectTool::move(ToolContext& context, const PointerEvent& event) {
  if(m_gesture == Gesture::NONE) {
    update_hover(context, event);
    return;
  }
  if(!event.m_buttons.testFlag(Qt::LeftButton)) {
    finish(context);
    update_hover(context, event);
    return;
  }
  if(m_gesture == Gesture::LAYOUT) {
    m_layout_handles.move(context, event);
    return;
  } else if(m_gesture == Gesture::HANDLE) {
    m_handles.move(context, event);
    return;
  } else if(m_gesture == Gesture::GUIDE) {
    m_guides.move(context, event);
    if(auto cursor = m_guides.hover(context, event.m_position)) {
      m_cursor = *cursor;
    }
    return;
  } else if(m_gesture == Gesture::VIEWPORT) {
    m_viewport.move(context, event);
    return;
  }
  if(m_gesture == Gesture::PENDING) {
    if(!is_dragged(m_press, event.m_position, DRAG_THRESHOLD)) {
      return;
    }
    begin_drag(context, event);
  }
  if(m_gesture == Gesture::MOVE) {
    update_move(context, event);
  } else if(m_gesture == Gesture::MARQUEE) {
    update_marquee(context, event);
  }
}

void SelectTool::release(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton) {
    return;
  }
  auto& selection = context.get_editor().get_selection();
  if(m_gesture == Gesture::PENDING && !m_removed.is_nil()) {
    selection.remove(m_removed);
    context.get_editor().get_context().enclose(selection.get_nodes());
  } else if(m_gesture == Gesture::PENDING && !m_clicked.is_nil()) {
    selection.select(m_clicked);
  } else if(m_gesture == Gesture::GUIDE) {
    m_guides.release(context, event);
  } else if(m_gesture == Gesture::MOVE && m_is_applied) {
    drop(context, event);
  } else if(m_gesture == Gesture::BADGE &&
      m_handles.find_lock_badge(context, event.m_position) == m_badge) {
    auto& editor = context.get_editor();
    editor.get_history().seal();
    editor.execute(
      std::make_unique<SetLockCommand>(std::vector{m_badge}, false));
    editor.get_history().seal();
  }
  finish(context);
  update_hover(context, event);
}

void SelectTool::double_click(
    ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton) {
    return;
  }
  if(m_handles.fit_text(context, event.m_position)) {
    return;
  }
  auto& editor = context.get_editor();
  auto& document = context.get_document();
  auto hit = find_hit(context, context.to_document(event.m_position));
  if(hit.is_nil() || is_artboard(document, hit)) {
    return;
  }
  auto& edit = editor.get_context();
  auto target = edit.resolve(hit);
  if(is_locked_node(document, target)) {
    return;
  }
  if(is_text_reference(document, target)) {
    editor.execute(std::make_unique<MakeEditableCommand>(
      std::vector{target}, "Edit Text"));
  }
  auto node = document.find(target);
  if(node && node->get_text()) {
    editor.get_selection().select(target);
    editor.get_text_selection().set(
      target, 0, node->get_text()->m_content->size());
    context.request_tool("text");
    return;
  }
  if(is_image_editable(document, target) && !(target == hit &&
      is_on_outline(context, target, event.m_position))) {
    editor.get_selection().select(target);
    context.request_tool("image_edit");
    return;
  }
  if(target == hit && is_point_editable(document, target)) {
    editor.get_selection().select(target);
    context.request_tool("path_edit");
    return;
  }
  if(!is_enterable(document, target) || target == hit) {
    return;
  }
  if(!edit.enter(target)) {
    return;
  }
  auto inner = edit.resolve(hit);
  if(is_shown_as_repeat_grid(document, target) && inner != hit &&
      edit.enter(inner)) {
    inner = edit.resolve(hit);
  }
  if(!inner.is_nil()) {
    editor.get_selection().select(inner);
  }
}

void SelectTool::leave(ToolContext& context) {
  if(m_gesture == Gesture::NONE) {
    context.get_snap_service().measure(std::nullopt, Rect());
    context.get_editor().get_context().set_hover(NodeId());
    m_inner_hover = NodeId();
    m_locked_hover = NodeId();
    m_guides.cancel(context);
    m_handles.leave();
    m_cursor = ToolCursor();
  }
}

bool SelectTool::key_press(ToolContext& context, const KeyEvent& event) {
  auto& editor = context.get_editor();
  if(m_layout_handles.key_press(event)) {
    if(m_gesture == Gesture::NONE) {
      update_hover(context, PointerEvent(
        m_pointer, Qt::NoButton, Qt::NoButton, event.m_modifiers));
    }
    return true;
  }
  if(event.m_key == Qt::Key_Escape) {
    if(m_gesture != Gesture::NONE) {
      cancel(context);
      return true;
    }
    return context.cancel_editing();
  }
  if(event.m_key == Qt::Key_Return || event.m_key == Qt::Key_Enter) {
    auto& document = context.get_document();
    auto nodes = editor.get_selection().get_nodes();
    if(m_gesture != Gesture::NONE || nodes.empty()) {
      return false;
    }
    auto text = std::find_if(nodes.begin(), nodes.end(), [&] (const auto& id) {
      auto node = document.find(id);
      return node && (node->get_text() || is_text_reference(document, id));
    });
    auto target = text == nodes.end() ? nodes.front() : *text;
    if(is_locked_node(document, target)) {
      return false;
    }
    if(text != nodes.end()) {
      if(is_text_reference(document, target)) {
        editor.execute(std::make_unique<MakeEditableCommand>(
          std::vector{target}, "Edit Text"));
      }
      if(auto node = document.find(target); node && node->get_text()) {
        editor.get_selection().select(target);
        editor.get_text_selection().set(
          target, 0, node->get_text()->m_content->size());
        context.request_tool("text");
        return true;
      }
      return false;
    } else if(is_image_editable(document, target)) {
      editor.get_selection().select(target);
      context.request_tool("image_edit");
      return true;
    } else if(!is_point_editable(document, target)) {
      return false;
    }
    editor.get_selection().select(target);
    context.request_tool("path_edit");
    return true;
  }
  auto delta = Point(0, 0);
  if(event.m_key == Qt::Key_Left) {
    delta = Point(-1, 0);
  } else if(event.m_key == Qt::Key_Right) {
    delta = Point(1, 0);
  } else if(event.m_key == Qt::Key_Up) {
    delta = Point(0, -1);
  } else if(event.m_key == Qt::Key_Down) {
    delta = Point(0, 1);
  } else {
    return false;
  }
  if(m_gesture != Gesture::NONE) {
    return true;
  }
  auto nodes = get_movable_nodes(context);
  if(nodes.empty()) {
    return false;
  }
  if(is_alt(event.m_modifiers)) {
    resize_nudge(context, std::move(nodes), delta, event.m_modifiers);
    return true;
  }
  std::erase_if(nodes, [&] (const auto& id) {
    return is_stacked(context.get_document(), id, delta);
  });
  if(nodes.empty()) {
    return true;
  }
  auto& document = context.get_document();
  auto& measurer = context.get_text_measurer();
  auto step = delta * NUDGE;
  if(is_shift(event.m_modifiers)) {
    step = delta * LARGE_NUDGE;
    auto artboard = editor.get_context().get_artboard();
    auto nudged = std::vector<NodeId>();
    for(auto& id :
        get_editable(document, editor.get_selection().get_nodes())) {
      if(find_artboard(document, id) == artboard) {
        nudged.push_back(id);
      }
    }
    if(auto bounds = get_world_bounds(
        document, nudged, BoundsType::GEOMETRY, measurer)) {
      step =
        get_large_nudge(document, artboard, bounds->get_top_left(), delta);
    }
  }
  if(auto bounds =
      get_world_bounds(document, nodes, BoundsType::GEOMETRY, measurer)) {
    step = keep_on_canvas(*bounds, step);
  }
  if(!editor.get_history().is_dirty()) {
    editor.get_history().seal();
  }
  if(!m_is_nudging) {
    m_is_nudging = true;
    m_layout_handles.begin_move(context);
  }
  editor.merge(std::make_unique<TranslateCommand>(
    std::move(nodes), step, get_nudge_label(delta)));
  auto count = ++m_nudge_count;
  context.schedule(NUDGE_DISPLAY_DELAY,
    [this, token = std::weak_ptr<int>(m_token), count] {
      if(token.lock() && count == m_nudge_count) {
        m_is_nudging = false;
      }
    });
  return true;
}

bool SelectTool::key_release(ToolContext& context, const KeyEvent& event) {
  if(m_layout_handles.key_release(event)) {
    if(m_gesture == Gesture::NONE) {
      update_hover(context, PointerEvent(
        m_pointer, Qt::NoButton, Qt::NoButton, event.m_modifiers));
    }
    return true;
  }
  return event.m_key == Qt::Key_Left || event.m_key == Qt::Key_Right ||
    event.m_key == Qt::Key_Up || event.m_key == Qt::Key_Down;
}

void SelectTool::resize_nudge(ToolContext& context, std::vector<NodeId> nodes,
    Point direction, Qt::KeyboardModifiers modifiers) {
  auto& document = context.get_document();
  auto& editor = context.get_editor();
  auto& measurer = context.get_text_measurer();
  if(nodes.size() == 1) {
    auto node = document.find(nodes.front());
    auto text = node ? node->get_text() : nullptr;
    if(text && std::holds_alternative<PositionedFrame>(text->m_frame)) {
      return;
    }
  }
  auto bounds =
    get_world_bounds(document, nodes, BoundsType::GEOMETRY, measurer);
  if(!bounds) {
    return;
  }
  auto step = direction * NUDGE;
  if(is_shift(modifiers)) {
    step = direction * LARGE_NUDGE;
    auto axis = Point(std::abs(direction.m_x), std::abs(direction.m_y));
    auto farthest = std::optional<Rect>();
    auto artboard = NodeId();
    for(auto& id : nodes) {
      auto box =
        get_world_bounds(document, id, BoundsType::GEOMETRY, measurer);
      if(box && (!farthest || dot(axis, box->get_bottom_right()) >
          dot(axis, farthest->get_bottom_right()))) {
        farthest = box;
        artboard = find_artboard(document, id);
      }
    }
    if(farthest) {
      step = get_large_nudge(
        document, artboard, farthest->get_bottom_right(), direction);
    }
  }
  if(!is_within_canvas(Rect(bounds->m_x, bounds->m_y,
      bounds->m_width + step.m_x, bounds->m_height + step.m_y))) {
    return;
  }
  auto label = get_resize_nudge_label(direction);
  auto command = std::unique_ptr<Command>();
  if(nodes.size() == 1) {
    command =
      make_nudge_resize(document, nodes.front(), step, label, measurer);
  } else {
    auto resized = Rect(bounds->m_x, bounds->m_y,
      std::max(bounds->m_width + step.m_x, MINIMUM_NUDGED_SIZE),
      std::max(bounds->m_height + step.m_y, MINIMUM_NUDGED_SIZE));
    command = std::make_unique<TransformCommand>(std::move(nodes),
      make_rect_mapping(*bounds, resized), label, TransformMode::RESIZE,
      ResizeRule::RESPONSIVE, measurer);
  }
  if(!command) {
    return;
  }
  if(!editor.get_history().is_dirty()) {
    editor.get_history().seal();
  }
  editor.merge(std::move(command));
}

void SelectTool::cancel(ToolContext& context) {
  auto& editor = context.get_editor();
  if(m_gesture == Gesture::LAYOUT) {
    m_layout_handles.cancel(context);
  } else if(m_gesture == Gesture::HANDLE) {
    m_handles.cancel(context);
  } else if(m_gesture == Gesture::GUIDE) {
    m_guides.cancel(context);
  } else if(m_gesture == Gesture::VIEWPORT) {
    m_viewport.cancel(context);
  } else if(m_gesture == Gesture::MOVE) {
    revert(context);
  } else if(m_gesture == Gesture::MARQUEE) {
    if(m_stashed_artboards.empty()) {
      editor.get_selection().select(m_stashed);
    } else {
      editor.get_selection().select(m_stashed_artboards);
    }
  }
  m_is_applied = false;
  m_clicked = NodeId();
  m_removed = NodeId();
  finish(context);
}

bool SelectTool::is_busy() const {
  return m_gesture != Gesture::NONE;
}

ToolCursor SelectTool::get_cursor() const {
  if(m_gesture == Gesture::HANDLE) {
    return m_handles.get_cursor();
  }
  return m_cursor;
}

void SelectTool::draw(
    const ToolContext& context, CanvasOverlay& overlay) const {
  m_guides.draw(context, overlay);
  m_viewport.draw(context, overlay, m_guides.get_horizontal_drag());
  auto& editor = context.get_editor();
  auto& selection = editor.get_selection();
  auto& document = context.get_document();
  auto& view = context.get_view();
  auto& edit = editor.get_context();
  draw_context(context, overlay);
  auto is_dragging = m_gesture == Gesture::MOVE ||
    (m_gesture == Gesture::HANDLE && m_handles.is_transforming());
  auto& hover = edit.get_hover();
  auto is_hovering = !is_dragging && m_gesture != Gesture::MARQUEE;
  if(is_hovering && !hover.is_nil() && !selection.contains(hover) &&
      !is_artboard(document, hover)) {
    draw_hover(context, hover, m_hover_box, SELECTION_COLOR, overlay);
  }
  if(is_hovering && hover.is_nil() && document.find(m_locked_hover) &&
      !selection.contains(m_locked_hover)) {
    draw_hover(
      context, m_locked_hover, m_hover_box, LOCKED_HOVER_COLOR, overlay);
  }
  if(is_hovering && document.find(m_inner_hover)) {
    auto color = INNER_HOVER_COLOR;
    if(is_locked_node(document, m_inner_hover) ||
        has_locked_container(document, m_inner_hover)) {
      color = LOCKED_HOVER_COLOR;
    }
    draw_hover(context, m_inner_hover, m_inner_box, color, overlay);
  }
  if(m_gesture != Gesture::MOVE && m_gesture != Gesture::GUIDE) {
    m_handles.draw(context, overlay, m_gesture != Gesture::MARQUEE);
  }
  if(!is_dragging && m_gesture != Gesture::MARQUEE) {
    m_layout_handles.draw(context, overlay);
  } else if(m_gesture == Gesture::MOVE) {
    m_layout_handles.draw_moved(context, overlay, m_nodes);
    draw_stack_preview(context, overlay);
  }
  if(m_is_nudging && m_gesture == Gesture::NONE) {
    m_layout_handles.draw_moved(context, overlay, selection.get_nodes());
  } else if(m_gesture == Gesture::HANDLE && m_handles.is_resizing()) {
    m_layout_handles.draw_resized(context, overlay);
  }
  if(m_gesture == Gesture::MARQUEE) {
    auto corners = std::array<Point, 4>({m_marquee.get_top_left(),
      Point(m_marquee.get_right(), m_marquee.get_top()),
      m_marquee.get_bottom_right(),
      Point(m_marquee.get_left(), m_marquee.get_bottom())});
    auto rect = make_rect(view.map(corners[0]), view.map(corners[2]));
    auto shape = OverlayShape();
    shape.m_center = rect.get_center();
    shape.m_size = rect.get_size();
    shape.m_fill = MARQUEE_FILL;
    shape.m_stroke = MARQUEE_STROKE;
    shape.m_stroke_width = LINE_WIDTH;
    overlay.m_shapes.push_back(shape);
  }
}

const std::optional<SelectionBox>& SelectTool::get_box(
    const ToolContext& context, const NodeId& id, CachedBox& cache) const {
  if(cache.m_id != id || cache.m_revision != context.get_revision()) {
    cache.m_id = id;
    cache.m_revision = context.get_revision();
    cache.m_box = get_selection_box(
      context.get_document(), std::vector{id}, context.get_text_measurer());
    cache.m_outline = get_outline(context.get_document(), id);
  }
  return cache.m_box;
}

NodeId SelectTool::resolve_target(ToolContext& context, const NodeId& hit,
    Qt::KeyboardModifiers modifiers, bool is_entering) const {
  auto& document = context.get_document();
  auto& edit = context.get_editor().get_context();
  if(is_control(modifiers)) {
    if(is_entering) {
      auto node = document.find(hit);
      if(!node || !edit.enter(node->m_parent)) {
        while(!edit.get_container().is_nil()) {
          edit.exit();
        }
      }
    }
    return hit;
  }
  if(is_entering) {
    while(!edit.get_container().is_nil() &&
        !is_ancestor(document, edit.get_container(), hit)) {
      edit.exit();
    }
  }
  return edit.resolve(hit);
}

void SelectTool::begin_drag(ToolContext& context, const PointerEvent& event) {
  m_clicked = NodeId();
  m_removed = NodeId();
  if(m_is_marquee_pending) {
    m_gesture = Gesture::MARQUEE;
    return;
  }
  m_nodes = get_movable_nodes(context);
  auto box = m_handles.get_box(context);
  if(m_nodes.empty() || !box) {
    m_gesture = Gesture::NONE;
    return;
  }
  m_box = *box;
  m_delta = Point(0, 0);
  m_is_horizontal = std::nullopt;
  m_gesture = Gesture::MOVE;
  m_is_copied = false;
  m_originals = m_nodes;
  context.get_editor().get_history().seal();
  m_drag_depth = context.get_editor().get_history().get_undo_count();
  if(is_alt(event.m_modifiers)) {
    copy(context);
  }
  context.get_editor().get_history().hold_layout(
    m_nodes, m_is_copied && m_nodes != m_originals);
  record_stack_origins(context);
  m_layout_handles.begin_move(context);
  context.get_snap_service().begin(
    get_container(context.get_document(), m_nodes), m_nodes);
}

void SelectTool::copy(ToolContext& context) {
  m_is_copied = true;
  auto& document = context.get_document();
  if(std::any_of(m_nodes.begin(), m_nodes.end(), [&] (const auto& id) {
      return is_artboard(document, id);
    })) {
    return;
  }
  auto& editor = context.get_editor();
  revert(context);
  m_delta = Point(0, 0);
  if(editor.execute(std::make_unique<DragCopyCommand>(m_nodes))) {
    m_nodes = get_top_level(document, editor.get_selection().get_nodes());
    m_is_applied = true;
  }
  record_stack_origins(context);
}

void SelectTool::revert(ToolContext& context) {
  auto& editor = context.get_editor();
  if(m_is_applied &&
      editor.get_history().get_undo_count() > m_drag_depth) {
    editor.undo();
  }
  m_is_applied = false;
}

void SelectTool::uncopy(ToolContext& context) {
  m_is_copied = false;
  if(m_nodes == m_originals) {
    return;
  }
  auto& editor = context.get_editor();
  revert(context);
  m_delta = Point(0, 0);
  m_nodes = m_originals;
  if(editor.get_selection().get_nodes() != m_originals) {
    editor.get_selection().select(m_originals);
  }
  record_stack_origins(context);
}

void SelectTool::update_move(ToolContext& context, const PointerEvent& event) {
  if(m_is_copied != is_alt(event.m_modifiers)) {
    auto& history = context.get_editor().get_history();
    history.release_layout();
    if(m_is_copied) {
      uncopy(context);
    } else {
      copy(context);
    }
    history.hold_layout(m_nodes, m_is_copied && m_nodes != m_originals);
    context.get_snap_service().begin(
      get_container(context.get_document(), m_nodes), m_nodes);
  }
  auto raw = context.to_document(event.m_position) - m_press_document;
  if(is_shift(event.m_modifiers)) {
    if(!m_is_horizontal) {
      m_is_horizontal = std::abs(raw.m_x) > std::abs(raw.m_y);
    }
    if(*m_is_horizontal) {
      raw.m_y = 0;
    } else {
      raw.m_x = 0;
    }
  } else {
    m_is_horizontal = std::nullopt;
  }
  auto bounds = m_box.m_transform.map(m_box.m_rect);
  raw = keep_on_canvas(bounds, raw);
  auto delta = context.get_snap_service().snap_move(
    bounds, raw, event.m_modifiers);
  if(m_is_horizontal && *m_is_horizontal) {
    delta.m_y = 0;
  } else if(m_is_horizontal) {
    delta.m_x = 0;
  }
  delta = keep_on_canvas(bounds, delta);
  auto step = delta - m_delta;
  if(step == Point(0, 0)) {
    return;
  }
  m_is_applied = static_cast<bool>(context.get_editor().merge(
    std::make_unique<TranslateCommand>(m_nodes, step, "Move Object")));
  m_delta = delta;
}

void SelectTool::update_marquee(
    ToolContext& context, const PointerEvent& event) {
  auto& document = context.get_document();
  auto& hit_tester = context.get_hit_tester();
  m_marquee =
    make_rect(m_press_document, context.to_document(event.m_position));
  auto artboards = std::vector<NodeId>();
  auto is_enclosed = false;
  auto nodes = std::vector<NodeId>();
  if(m_scope.is_nil()) {
    auto enclosed = hit_tester.query(NodeId(), m_marquee, true);
    for(auto& id : hit_tester.query(NodeId(), m_marquee)) {
      if(is_artboard(document, id)) {
        artboards.push_back(id);
        if(std::find(enclosed.begin(), enclosed.end(), id) !=
            enclosed.end()) {
          is_enclosed = true;
        }
        auto children = hit_tester.query(id, m_marquee);
        nodes.insert(nodes.end(), children.begin(), children.end());
      } else {
        nodes.push_back(id);
      }
    }
  } else {
    nodes = hit_tester.query(m_scope, m_marquee);
  }
  auto is_multiple = is_enclosed && artboards.size() > 1;
  if(is_multiple) {
    nodes = artboards;
  }
  auto is_artboard_mode = false;
  if(is_shift(event.m_modifiers)) {
    if(m_stashed_artboards.empty() && is_multiple) {
      nodes = artboards;
      is_artboard_mode = true;
    } else if((is_enclosed && m_stashed_artboards.size() == 1) ||
        m_stashed_artboards.size() > 1) {
      artboards = get_symmetric_difference(artboards, m_stashed_artboards);
      nodes = artboards;
      is_artboard_mode = true;
    } else {
      nodes = get_symmetric_difference(nodes, m_stashed);
    }
  } else if(is_multiple || (is_enclosed && nodes.empty())) {
    nodes = artboards;
    is_artboard_mode = true;
  }
  auto& previous =
    is_artboard_mode ? m_previous_artboards : m_previous_selection;
  auto reached = std::unordered_set<NodeId>(nodes.begin(), nodes.end());
  auto ordered = std::vector<NodeId>();
  auto members = std::unordered_set<NodeId>();
  for(auto& id : previous) {
    if(reached.contains(id) && members.insert(id).second) {
      ordered.push_back(id);
    }
  }
  for(auto& id : nodes) {
    if(members.insert(id).second) {
      ordered.push_back(id);
    }
  }
  if(auto origin = document.find(m_locked_origin);
      origin && origin->m_header.m_is_locked &&
      !is_locked_node(document, m_scope)) {
    std::erase(ordered, m_locked_origin);
  }
  m_previous_selection = ordered;
  if(is_artboard_mode) {
    m_previous_artboards = ordered;
  } else {
    m_previous_artboards = artboards;
  }
  auto& selection = context.get_editor().get_selection();
  if(selection.get_nodes() != ordered) {
    selection.select(ordered);
  }
}

void SelectTool::update_hover(
    ToolContext& context, const PointerEvent& event) {
  auto& edit = context.get_editor().get_context();
  m_pointer = event.m_position;
  m_cursor = ToolCursor();
  auto is_grid = !m_layout_handles.get_grid(context).is_nil();
  auto handle = m_handles.hover(context, event.m_position);
  auto layout = m_layout_handles.hover(
    context, event.m_position, event.m_modifiers, static_cast<bool>(handle));
  if(is_grid && handle) {
    m_cursor = *handle;
  } else if(layout) {
    m_cursor = *layout;
  } else if(handle) {
    m_cursor = *handle;
  } else if(auto cursor = m_viewport.hover(context, event.m_position)) {
    m_cursor = *cursor;
  } else if(auto cursor = m_guides.hover(context, event.m_position)) {
    m_cursor = *cursor;
  }
  auto hover = context.get_titles().find(event.m_position);
  auto measured = hover;
  m_inner_hover = NodeId();
  m_locked_hover = NodeId();
  if(hover.is_nil() &&
      context.get_flow_labels().find(context, event.m_position).is_nil()) {
    auto point = context.to_document(event.m_position);
    auto hit = find_hit(context, point);
    if(is_artboard(context.get_document(), hit)) {
      measured = hit;
    } else if(!hit.is_nil()) {
      if(is_control(event.m_modifiers)) {
        hit = cycle_hit(context, point, hit);
      }
      hover = resolve_target(context, hit, event.m_modifiers, false);
      measured = hover;
      if(!is_control(event.m_modifiers)) {
        m_inner_hover = find_inner_hover(context.get_document(), hover, hit);
      }
    }
  }
  if(is_locked_node(context.get_document(), hover)) {
    m_locked_hover = hover;
    edit.set_hover(NodeId());
  } else {
    edit.set_hover(hover);
  }
  measure(context, m_handles.get_box(context), measured, event.m_modifiers);
}

void SelectTool::drop(ToolContext& context, const PointerEvent& event) {
  auto& editor = context.get_editor();
  auto& document = context.get_document();
  auto offset = get_cross_offset(document, m_nodes, m_delta);
  if(offset != Point(0, 0)) {
    editor.merge(std::make_unique<TranslateCommand>(
      m_nodes, Point(-offset.m_x, -offset.m_y), "Move Object"));
  }
  editor.get_history().set_pointer(context.to_document(event.m_position));
  editor.get_history().release_settling();
  auto primary = editor.get_selection().get_primary();
  if(document.find(primary)) {
    editor.get_context().set_artboard(find_artboard(document, primary));
  }
}

void SelectTool::finish(ToolContext& context) {
  if(m_gesture == Gesture::LAYOUT) {
    m_layout_handles.release(context);
  } else if(m_gesture == Gesture::VIEWPORT) {
    m_viewport.release(context);
  } else if(m_gesture == Gesture::HANDLE) {
    m_handles.release(context);
  } else if(m_gesture == Gesture::MOVE) {
    context.get_editor().get_history().release_layout();
    context.get_editor().get_history().seal();
    context.get_snap_service().end();
    m_stack_origins.clear();
    context.set_floating({});
  }
  m_gesture = Gesture::NONE;
  m_is_marquee_pending = false;
  m_marquee = Rect(0, 0, 0, 0);
  m_nodes.clear();
  m_stashed.clear();
  m_stashed_artboards.clear();
}

void SelectTool::draw_context(
    const ToolContext& context, CanvasOverlay& overlay) const {
  auto& document = context.get_document();
  auto& container = context.get_editor().get_context().get_container();
  auto chain = std::vector<NodeId>();
  for(auto node = document.find(container); node && !node->get_artboard();
      node = document.find(node->m_parent)) {
    chain.push_back(node->get_id());
    if(node->m_parent.is_nil()) {
      break;
    }
  }
  if(chain.empty()) {
    return;
  }
  auto get_color = [&] (const NodeId& id) {
    if(is_locked_node(document, id)) {
      return LOCKED_CONTEXT_COLOR;
    } else if(is_repeat_grid(document, id) ||
        get_instance_role(document.get(id))) {
      return GRID_CONTEXT_COLOR;
    }
    return CONTEXT_COLOR;
  };
  auto& view = context.get_view();
  auto outline = [&] (const NodeId& id, std::size_t slot) ->
      const std::optional<SelectionBox>& {
    auto& box = get_box(context, id, m_context_boxes[slot]);
    if(box) {
      add_context_outline(
        overlay, to_view(view, box->get_corners()), get_color(id));
    }
    return box;
  };
  auto& inner = document.get(container);
  if(!get_instance_role(inner) && !is_scroll_group(document, container) &&
      has_visible_leaf(document, container)) {
    outline(container, 0);
  }
  auto find = [&] (auto is_kind) {
    auto i = std::find_if(chain.begin(), chain.end(), is_kind);
    if(i == chain.end()) {
      return NodeId();
    }
    return *i;
  };
  auto grid = find([&] (const auto& id) {
    return is_repeat_grid(document, id);
  });
  if(!grid.is_nil()) {
    outline(grid, 1);
  }
  auto component = find([&] (const auto& id) {
    return get_instance_role(document.get(id)) != nullptr;
  });
  if(!component.is_nil()) {
    outline(component, 2);
  }
  if(auto padding = find_content_padding(document, container)) {
    auto is_component = component == container;
    auto& box =
      get_box(context, container, m_context_boxes[is_component ? 2 : 0]);
    if(box) {
      auto content = *box;
      content.m_rect = shrink(content.m_rect, *padding);
      auto size = context.get_size();
      add_box_outline(overlay,
        inset_outline(to_view(view, content.get_corners())),
        is_component ? COMPONENT_CONTENT_COLOR : CONTENT_COLOR,
        {true, true, true, true}, Rect(0, 0, size.m_width, size.m_height));
    }
  }
  auto scroll = find([&] (const auto& id) {
    return is_scroll_group(document, id);
  });
  if(scroll.is_nil()) {
    return;
  }
  if(m_content_box.m_id != scroll ||
      m_content_box.m_revision != context.get_revision()) {
    m_content_box.m_id = scroll;
    m_content_box.m_revision = context.get_revision();
    m_content_box.m_box = std::nullopt;
    if(auto content = get_content_bounds(document, scroll,
        BoundsType::GEOMETRY, context.get_text_measurer())) {
      auto& role = *document.get(scroll).get_group()->m_scroll_group;
      m_content_box.m_box = SelectionBox(
        unite(*content, get_scroll_frame(role, *content)),
        get_world_transform(document, scroll));
    }
  }
  if(auto& content = m_content_box.m_box) {
    add_context_outline(
      overlay, to_view(view, content->get_corners()), get_color(scroll));
  }
  auto& box = get_box(context, scroll, m_context_boxes[3]);
  if(!box) {
    return;
  }
  auto direction =
    document.get(scroll).get_group()->m_scroll_group->m_direction;
  auto corners = to_view(view, box->get_corners());
  auto size = context.get_size();
  auto visible = Rect(0, 0, size.m_width, size.m_height);
  if(direction != ScrollDirection::HORIZONTAL) {
    add_viewport_line(
      overlay, corners[0], corners[1], SELECTION_COLOR, visible);
    add_viewport_line(
      overlay, corners[3], corners[2], SELECTION_COLOR, visible);
  }
  if(direction != ScrollDirection::VERTICAL) {
    add_viewport_line(
      overlay, corners[1], corners[2], SELECTION_COLOR, visible);
    add_viewport_line(
      overlay, corners[0], corners[3], SELECTION_COLOR, visible);
  }
}

void SelectTool::draw_hover(const ToolContext& context, const NodeId& hover,
    CachedBox& cache, Color color, CanvasOverlay& overlay) const {
  auto& box = get_box(context, hover, cache);
  auto& view = context.get_view();
  if(cache.m_outline &&
      add_path_outline(overlay, *cache.m_outline, view, color)) {
    return;
  }
  if(box) {
    add_box_outline(
      overlay, inset_outline(to_view(view, box->get_corners())), color);
  }
}
void SelectTool::record_stack_origins(ToolContext& context) {
  m_stack_origins.clear();
  auto& document = context.get_document();
  for(auto& id : m_nodes) {
    auto node = document.find(id);
    auto parent = node && !node->m_parent.is_nil() ?
      document.find(node->m_parent) : nullptr;
    auto group = parent ? parent->get_group() : nullptr;
    if(!group || !group->m_stack) {
      continue;
    }
    auto items = get_stack_items(document, parent->get_id());
    if(std::find(items.begin(), items.end(), id) == items.end()) {
      m_stack_origins.clear();
      break;
    }
    if(auto bounds = get_bounds(document, id, get_transform(document, id),
        BoundsType::GEOMETRY, context.get_text_measurer())) {
      m_stack_origins.emplace_back(id, *bounds);
    }
  }
  auto floating = std::vector<NodeId>();
  for(auto& origin : m_stack_origins) {
    floating.push_back(origin.first);
  }
  context.set_floating(std::move(floating));
}

void SelectTool::draw_stack_preview(
    const ToolContext& context, CanvasOverlay& overlay) const {
  if(m_stack_origins.empty()) {
    return;
  }
  auto& document = context.get_document();
  auto& measurer = context.get_text_measurer();
  auto stack = document.get(m_stack_origins.front().first).m_parent;
  auto node = document.find(stack);
  auto group = node ? node->get_group() : nullptr;
  if(!group || !group->m_stack) {
    return;
  }
  auto& role = *group->m_stack;
  auto is_vertical = role.m_orientation == Orientation::VERTICAL;
  auto find_origin = [&] (const NodeId& id) -> const Rect* {
    for(auto& origin : m_stack_origins) {
      if(origin.first == id) {
        return &origin.second;
      }
    }
    return nullptr;
  };
  auto items = std::vector<std::pair<NodeId, Rect>>();
  for(auto& item : get_stack_items(document, stack)) {
    if(!document.get(item).m_header.m_is_visible) {
      continue;
    }
    if(auto bounds = get_bounds(document, item,
        get_transform(document, item), BoundsType::GEOMETRY, measurer)) {
      items.emplace_back(item, *bounds);
    }
  }
  auto start = std::optional<double>();
  auto cross = std::optional<std::pair<double, double>>();
  for(auto& [item, bounds] : items) {
    if(auto origin = find_origin(item)) {
      auto value = is_vertical ? origin->m_y : origin->m_x;
      start = start ? std::min(*start, value) : value;
      continue;
    }
    auto value = is_vertical ? bounds.m_y : bounds.m_x;
    start = start ? std::min(*start, value) : value;
    auto low = is_vertical ? bounds.m_x : bounds.m_y;
    auto high = is_vertical ? bounds.get_right() : bounds.get_bottom();
    cross = cross ? std::pair(std::min(cross->first, low),
      std::max(cross->second, high)) : std::pair(low, high);
  }
  if(!start || !cross) {
    return;
  }
  auto matrix =
    context.get_view() * get_world_transform(document, stack);
  if(m_is_copied) {
    auto copy = std::find_if(items.begin(), items.end(),
      [&] (const auto& item) {
        return find_origin(item.first) != nullptr;
      });
    if(copy == items.end() || !cross) {
      return;
    }
    auto get_start = [&] (const Rect& rect) {
      return is_vertical ? rect.m_y : rect.m_x;
    };
    auto get_end = [&] (const Rect& rect) {
      return is_vertical ? rect.get_bottom() : rect.get_right();
    };
    auto key = (get_start(copy->second) + get_end(copy->second)) / 2;
    auto others = std::vector<std::pair<NodeId, Rect>>();
    for(auto& item : items) {
      if(!find_origin(item.first)) {
        others.push_back(item);
      }
    }
    auto next = std::find_if(others.begin(), others.end(),
      [&] (const auto& item) {
        return (get_start(item.second) + get_end(item.second)) / 2 > key;
      });
    auto at = 0.0;
    if(next == others.begin()) {
      at = get_start(next->second);
    } else {
      auto& previous = *std::prev(next);
      at = get_end(previous.second);
      if(next != others.end()) {
        at += std::max(
          get_stack_margin(document, role, previous.first), 0.0) / 2;
      }
    }
    auto from =
      is_vertical ? Point(cross->first, at) : Point(at, cross->first);
    auto to =
      is_vertical ? Point(cross->second, at) : Point(at, cross->second);
    overlay.m_shapes.push_back(make_overlay_line(matrix.map(from),
      matrix.map(to), DUPLICATE_LINE_WIDTH, DUPLICATE_COLOR));
    return;
  }
  auto position = *start;
  for(auto& [item, bounds] : items) {
    auto extent = is_vertical ? bounds.m_height : bounds.m_width;
    if(auto origin = find_origin(item)) {
      auto slot = *origin;
      if(is_vertical) {
        slot.m_y = position;
      } else {
        slot.m_x = position;
      }
      add_preview_box(overlay, matrix, slot);
    }
    position += extent + get_stack_margin(document, role, item);
  }
}
