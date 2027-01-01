#include <algorithm>
#include <cmath>
#include <optional>
#include <variant>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/Layouts.hpp"
#include "Rellu/Commands/ResponsiveResize.hpp"
#include "Rellu/Tools/DrawTool.hpp"
#include "Rellu/Tools/SelectionBox.hpp"

using namespace Rellu;

namespace {
  double get_sign(double value) {
    if(value < 0) {
      return -1;
    }
    return 1;
  }

  Point round_point(Point point) {
    return Point(std::round(point.m_x), std::round(point.m_y));
  }

  bool is_compound(const Node* node) {
    auto shape = node ? node->get_shape() : nullptr;
    return shape && std::holds_alternative<CompoundShape>(shape->m_geometry);
  }

  struct StackPlace {
    bool m_is_vertical;
    NodeId m_next;
    double m_start;
    double m_end;
  };

  std::optional<StackPlace> find_stack_place(const Document& document,
      const NodeId& stack, const NodeId& id, Point point) {
    auto node = document.find(stack);
    auto group = node ? node->get_group() : nullptr;
    if(!group || !group->m_stack) {
      return std::nullopt;
    }
    auto inverse = invert(get_world_transform(document, stack));
    if(!inverse) {
      return std::nullopt;
    }
    auto place = StackPlace(
      group->m_stack->m_orientation == Orientation::VERTICAL, NodeId(), 0, 0);
    auto get_along = [&] (Point value) {
      return place.m_is_vertical ? value.m_y : value.m_x;
    };
    auto start = get_along(inverse->map(point));
    auto is_found = false;
    for(auto& item : get_stack_items(document, stack)) {
      if(item == id || !document.get(item).m_header.m_is_visible) {
        continue;
      }
      auto rect = get_bounds(document, item, get_transform(document, item));
      if(!rect) {
        continue;
      }
      is_found = true;
      place.m_end = get_along(rect->get_bottom_right());
      if(place.m_end > start) {
        place.m_next = item;
        place.m_start = get_along(rect->get_top_left());
        break;
      }
    }
    if(!is_found) {
      return std::nullopt;
    }
    return place;
  }
}

DrawTool::DrawTool(std::string prefix, CursorKind crosshair)
  : m_is_pressed(false),
    m_is_applied(false),
    m_is_held(false),
    m_prefix(std::move(prefix)),
    m_crosshair(crosshair),
    m_press(0, 0),
    m_start(0, 0),
    m_cursor(crosshair) {}

void DrawTool::press(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton) {
    return;
  }
  if(m_is_pressed) {
    finish(context);
  }
  if(m_layout_handles.is_active()) {
    m_layout_handles.release(context);
  }
  if(m_handles.is_active()) {
    m_handles.release(context);
  }
  update_hover(context, event.m_position, event.m_modifiers);
  if(m_handles.press(context, event) ||
      (!m_layout_handles.get_grid(context).is_nil() &&
        m_layout_handles.press(context, event))) {
    return;
  }
  m_is_pressed = true;
  m_is_applied = false;
  m_press = event.m_position;
  m_start = context.to_document(event.m_position);
  m_header = std::nullopt;
  auto& snap = context.get_snap_service();
  snap.begin(find_parent(context, m_start), std::vector<NodeId>());
  m_start = snap.snap_point(m_start, SnapAxes::BOTH, event.m_modifiers);
  context.get_editor().get_history().seal();
}

void DrawTool::move(ToolContext& context, const PointerEvent& event) {
  if(m_layout_handles.is_active() || m_handles.is_active()) {
    if(!event.m_buttons.testFlag(Qt::LeftButton)) {
      m_layout_handles.release(context);
      m_handles.release(context);
      update_hover(context, event.m_position, event.m_modifiers);
    } else if(m_layout_handles.is_active()) {
      m_layout_handles.move(context, event);
    } else {
      m_handles.move(context, event);
    }
    return;
  }
  if(!m_is_pressed) {
    update_hover(context, event.m_position, event.m_modifiers);
    return;
  }
  if(!event.m_buttons.testFlag(Qt::LeftButton)) {
    finish(context);
    return;
  }
  update(context, event);
}

void DrawTool::release(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton) {
    return;
  }
  if(m_layout_handles.is_active() || m_handles.is_active()) {
    m_layout_handles.release(context);
    m_handles.release(context);
    update_hover(context, event.m_position, event.m_modifiers);
    return;
  } else if(!m_is_pressed) {
    return;
  }
  update(context, event);
  if(!m_is_applied) {
    click(context, m_start);
  } else if(m_header) {
    complete(context, m_header->m_id);
  }
  finish(context);
  update_hover(context, event.m_position, event.m_modifiers);
}

void DrawTool::leave(ToolContext& context) {
  if(!is_busy()) {
    m_cursor = ToolCursor(m_crosshair);
    m_handles.leave();
    context.get_snap_service().end();
  }
}

bool DrawTool::key_press(ToolContext& context, const KeyEvent& event) {
  if(event.m_key != Qt::Key_Escape) {
    return false;
  }
  if(is_busy()) {
    cancel(context);
  } else {
    context.cancel_editing();
  }
  return true;
}

void DrawTool::cancel(ToolContext& context) {
  m_layout_handles.cancel(context);
  m_handles.cancel(context);
  if(m_is_applied) {
    context.get_editor().undo();
  }
  m_is_applied = false;
  finish(context);
}

bool DrawTool::is_busy() const {
  return m_is_pressed || m_handles.is_active() || m_layout_handles.is_active();
}

ToolCursor DrawTool::get_cursor() const {
  if(m_handles.is_active()) {
    return m_handles.get_cursor();
  }
  return m_cursor;
}

void DrawTool::draw(const ToolContext& context, CanvasOverlay& overlay) const {
  if(m_is_pressed) {
    return;
  }
  m_handles.draw(context, overlay, true);
  if(!m_handles.is_transforming() && (m_layout_handles.is_active() ||
      !m_layout_handles.get_grid(context).is_nil())) {
    m_layout_handles.draw(context, overlay);
  }
}

Point DrawTool::snap_end(
    ToolContext& context, Point end, Qt::KeyboardModifiers modifiers) {
  if(modifiers.testFlag(Qt::ShiftModifier) ||
      modifiers.testFlag(Qt::AltModifier)) {
    return end;
  }
  return context.get_snap_service().snap_point(end, SnapAxes::BOTH, modifiers);
}

Rect DrawTool::make_box(ToolContext& context, Point start, Point end,
    Qt::KeyboardModifiers modifiers,
    const std::optional<Size>& aspect) const {
  auto box = Rect(0, 0, 0, 0);
  if(aspect) {
    box = make_drawn_box(start, end, modifiers, *aspect);
  } else {
    box = make_drawn_box(start, end, modifiers);
  }
  auto is_constrained = modifiers.testFlag(Qt::ShiftModifier);
  auto is_centered = modifiers.testFlag(Qt::AltModifier);
  if(!is_constrained && !is_centered) {
    return box;
  }
  auto get_side = [&] (double from, double to) {
    if(is_centered) {
      return SnapSide::CENTER;
    } else if(to < from) {
      return SnapSide::START;
    }
    return SnapSide::END;
  };
  auto horizontal = get_side(start.m_x, end.m_x);
  auto vertical = get_side(start.m_y, end.m_y);
  auto kept = std::optional<Size>();
  if(is_constrained) {
    kept = aspect.value_or(Size(1, 1));
  }
  auto snapped = context.get_snap_service().snap_box(
    box, horizontal, vertical, kept, modifiers);
  if(snapped == box) {
    return box;
  }
  auto round = [] (double& position, double& length, SnapSide side) {
    auto size = std::max(length, 1.0);
    if(side == SnapSide::CENTER) {
      size = std::floor(size / 2 + 0.5);
      position += length / 2 - size;
      length = 2 * size;
    } else if(side == SnapSide::START) {
      size = std::floor(size + 0.5);
      position += length - size;
      length = size;
    } else {
      length = std::floor(size + 0.5);
    }
  };
  round(snapped.m_x, snapped.m_width, horizontal);
  round(snapped.m_y, snapped.m_height, vertical);
  return snapped;
}

void DrawTool::click(ToolContext& context, Point point) {}

void DrawTool::complete(ToolContext& context, const NodeId& id) {}

NodeId DrawTool::find_parent(const ToolContext& context, Point point) const {
  return find_drawing_parent(context, point);
}

bool DrawTool::is_drawing() const {
  return m_is_pressed && m_is_applied;
}

const NodeId& DrawTool::get_drawing_parent() const {
  return m_parent;
}

const Matrix& DrawTool::get_drawing_transform() const {
  return m_parent_transform;
}

void DrawTool::redraw(ToolContext& context) {
  if(is_drawing()) {
    update(context, m_last);
  }
}

void DrawTool::update(ToolContext& context, const PointerEvent& event) {
  m_last = event;
  if(!m_is_applied && !is_dragged(m_press, event.m_position, DRAG_THRESHOLD)) {
    return;
  }
  if(!m_header) {
    m_header = NodeHeader();
    m_header->m_id = generate_node_id();
    m_header->m_name = make_node_name(context.get_document(), m_prefix);
    m_parent = find_parent(context, m_start);
    m_parent_transform =
      get_world_transform(context.get_document(), m_parent);
    m_header->m_constraints = infer_drawn_constraints(context.get_document(),
      m_parent, m_start, context.get_text_measurer());
    m_is_held = hold_drawn_layout(context, m_parent, m_header->m_id);
  }
  auto end = snap_end(
    context, context.to_document(event.m_position), event.m_modifiers);
  auto command =
    make_command(context, *m_header, m_start, end, event.m_modifiers);
  if(!command) {
    return;
  }
  auto& editor = context.get_editor();
  if(m_is_applied) {
    editor.undo();
    m_is_applied = false;
  }
  m_is_applied = static_cast<bool>(editor.execute(std::move(command)));
  if(auto bounds = get_world_bounds(context.get_document(), m_header->m_id,
      BoundsType::GEOMETRY, context.get_text_measurer())) {
    context.get_snap_service().place(*bounds);
  }
}

void DrawTool::update_hover(ToolContext& context, Point position,
    Qt::KeyboardModifiers modifiers) {
  m_cursor = ToolCursor(m_crosshair);
  auto layout = std::optional<ToolCursor>();
  if(!m_layout_handles.get_grid(context).is_nil()) {
    layout = m_layout_handles.hover(context, position);
  }
  auto& snap = context.get_snap_service();
  if(auto cursor = m_handles.hover(context, position)) {
    m_cursor = *cursor;
    snap.end();
    return;
  } else if(layout) {
    m_cursor = *layout;
    snap.end();
    return;
  }
  auto point = context.to_document(position);
  snap.begin(find_parent(context, point), std::vector<NodeId>());
  snap.snap_point(point, SnapAxes::BOTH, modifiers);
}

void DrawTool::finish(ToolContext& context) {
  if(m_is_held) {
    auto& editor = context.get_editor();
    auto& document = context.get_document();
    if(auto node = m_is_applied ? document.find(m_header->m_id) : nullptr) {
      auto id = node->get_id();
      auto parent = node->m_parent;
      if(auto bounds = get_bounds(document, id, get_transform(document, id))) {
        auto offset = get_stack_offset(document, parent, id, *bounds, m_start);
        if(offset != Point(0, 0)) {
          auto header = node->m_header;
          header.m_transform =
            make_translation(offset.m_x, offset.m_y) * header.m_transform;
          editor.merge(std::make_unique<InsertNodeCommand>(
            std::string(), parent, std::move(header), node->m_payload));
        }
      }
    }
    editor.get_history().release_layout();
    m_is_held = false;
  }
  if(m_is_applied) {
    context.get_editor().get_history().seal();
  }
  if(m_is_pressed) {
    context.get_snap_service().end();
  }
  m_is_pressed = false;
  m_is_applied = false;
  m_header = std::nullopt;
}

Rect Rellu::make_drawn_box(
    Point start, Point end, Qt::KeyboardModifiers modifiers) {
  auto origin = round_point(start);
  auto delta = round_point(end) - origin;
  if(modifiers.testFlag(Qt::ShiftModifier)) {
    auto side = std::min(std::abs(delta.m_x), std::abs(delta.m_y));
    delta = Point(get_sign(delta.m_x) * side, get_sign(delta.m_y) * side);
  }
  if(modifiers.testFlag(Qt::AltModifier)) {
    auto half = Point(std::abs(delta.m_x), std::abs(delta.m_y));
    return Rect(origin.m_x - half.m_x, origin.m_y - half.m_y, 2 * half.m_x,
      2 * half.m_y);
  }
  auto corner = origin + delta;
  return Rect(std::min(origin.m_x, corner.m_x),
    std::min(origin.m_y, corner.m_y), std::abs(delta.m_x),
    std::abs(delta.m_y));
}

Rect Rellu::make_drawn_box(Point start, Point end,
    Qt::KeyboardModifiers modifiers, Size aspect) {
  if(!modifiers.testFlag(Qt::ShiftModifier)) {
    return make_drawn_box(start, end, modifiers);
  }
  auto origin = round_point(start);
  auto delta = round_point(end) - origin;
  auto is_centered = modifiers.testFlag(Qt::AltModifier);
  if(is_centered) {
    delta = Point(2 * delta.m_x, 2 * delta.m_y);
  }
  auto width = std::abs(delta.m_x);
  auto height = std::abs(delta.m_y);
  if(!(width > 0) || !(height > 0)) {
    return Rect(origin.m_x, origin.m_y, 0, 0);
  }
  auto fitted = aspect.m_width / aspect.m_height * height;
  if(fitted < width) {
    width = fitted;
  } else {
    height = aspect.m_height / aspect.m_width * width;
  }
  auto snap = [&] (double size) {
    size = std::max(size, 1.0);
    if(is_centered) {
      return 2 * std::round(size / 2);
    }
    return std::round(size);
  };
  width = snap(width);
  height = snap(height);
  if(is_centered) {
    return Rect(origin.m_x - width / 2, origin.m_y - height / 2, width,
      height);
  }
  return Rect(delta.m_x < 0 ? origin.m_x - width : origin.m_x,
    delta.m_y < 0 ? origin.m_y - height : origin.m_y, width, height);
}

bool Rellu::hold_drawn_layout(
    ToolContext& context, const NodeId& parent, const NodeId& id) {
  auto node = context.get_document().find(parent);
  auto group = node ? node->get_group() : nullptr;
  if(!group || !group->m_stack) {
    return false;
  }
  context.get_editor().get_history().hold_layout(std::vector{id});
  return true;
}

Point Rellu::get_stack_offset(const Document& document, const NodeId& stack,
    const NodeId& id, const Rect& bounds, Point point) {
  auto place = find_stack_place(document, stack, id, point);
  if(!place) {
    return Point(0, 0);
  }
  auto key = place->m_end + 1;
  if(!place->m_next.is_nil()) {
    key = place->m_start;
  }
  if(place->m_is_vertical) {
    return Point(0, key - bounds.get_center().m_y);
  }
  return Point(key - bounds.get_center().m_x, 0);
}

std::optional<std::size_t> Rellu::get_stack_index(const Document& document,
    const NodeId& stack, const NodeId& id, Point point) {
  auto place = find_stack_place(document, stack, id, point);
  if(!place) {
    return std::nullopt;
  }
  auto children = document.get(stack).m_children;
  std::erase(children, id);
  if(place->m_next.is_nil()) {
    auto& role = *document.get(stack).get_group()->m_stack;
    if(role.m_has_background && !children.empty()) {
      return 1;
    }
    return 0;
  }
  return static_cast<std::size_t>(std::find(children.begin(), children.end(),
    place->m_next) - children.begin()) + 1;
}

NodeId Rellu::find_drawing_parent(const Document& document, Point point) {
  auto& canvas = document.get_canvas();
  for(auto i = canvas.rbegin(); i != canvas.rend(); ++i) {
    auto node = document.find(*i);
    if(!node || !node->m_header.m_is_visible) {
      continue;
    }
    if(auto artboard = node->get_artboard();
        artboard && artboard->m_frame.contains(point)) {
      return *i;
    }
  }
  return NodeId();
}

NodeId Rellu::find_drawing_parent(const ToolContext& context, Point point) {
  auto& document = context.get_document();
  auto container = context.get_editor().get_context().get_container();
  auto current = container;
  while(auto node = document.find(current)) {
    auto rendered = find_rendered_node(document, current);
    if(auto group = rendered ? rendered->get_group() : nullptr) {
      if(group->m_repeat_grid && current == container) {
        return find_drawing_parent(document, point);
      }
    } else if(!node->get_artboard() && !is_compound(rendered)) {
      return find_drawing_parent(document, point);
    }
    current = node->m_parent;
  }
  if(!container.is_nil() && document.find(container)) {
    return container;
  }
  return find_drawing_parent(document, point);
}
