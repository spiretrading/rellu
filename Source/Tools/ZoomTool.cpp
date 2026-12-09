#include <algorithm>
#include <array>
#include <cmath>
#include "Rellu/Tools/ZoomTool.hpp"

using namespace Rellu;

namespace {
  constexpr auto OUTLINE_COLOR = make_color(38, 128, 235, 0.5);
  constexpr auto FILL_COLOR = make_color(255, 255, 255, 0.2);
  constexpr auto LINE_WIDTH = 1.0;
  constexpr auto DASH_LENGTH = 2.0;
  constexpr auto DASH_OFFSET = 0.5;

  Rect make_rect(Point first, Point second) {
    auto left = std::min(first.m_x, second.m_x);
    auto top = std::min(first.m_y, second.m_y);
    return Rect(left, top, std::max(first.m_x, second.m_x) - left,
      std::max(first.m_y, second.m_y) - top);
  }
}

ZoomTool::ZoomTool()
  : m_is_pressed(false),
    m_is_dragging(false),
    m_is_zooming_out(false),
    m_press(0, 0),
    m_position(0, 0) {}

void ZoomTool::press(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton) {
    return;
  }
  m_is_zooming_out = event.m_modifiers.testFlag(Qt::AltModifier);
  m_is_pressed = true;
  m_is_dragging = false;
  m_press = event.m_position;
  m_position = event.m_position;
}

void ZoomTool::move(ToolContext& context, const PointerEvent& event) {
  m_is_zooming_out = event.m_modifiers.testFlag(Qt::AltModifier);
  if(!m_is_pressed) {
    return;
  }
  if(!event.m_buttons.testFlag(Qt::LeftButton)) {
    cancel(context);
    return;
  }
  m_position = event.m_position;
  if(is_dragged(m_press, m_position, DRAG_THRESHOLD)) {
    m_is_dragging = true;
  }
}

void ZoomTool::release(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton || !m_is_pressed) {
    return;
  }
  m_position = event.m_position;
  if(is_dragged(m_press, m_position, DRAG_THRESHOLD)) {
    m_is_dragging = true;
  }
  auto is_dragging = m_is_dragging;
  m_is_pressed = false;
  m_is_dragging = false;
  if(event.m_modifiers.testFlag(Qt::AltModifier)) {
    context.zoom(1 / ZOOM_STEP, m_position);
  } else if(is_dragging) {
    context.zoom_to(make_rect(
      context.to_document(m_press), context.to_document(m_position)));
  } else {
    context.zoom(ZOOM_STEP, m_position);
  }
}

bool ZoomTool::key_press(ToolContext& context, const KeyEvent& event) {
  if(event.m_key != Qt::Key_Escape) {
    return false;
  }
  if(m_is_pressed) {
    cancel(context);
  } else {
    context.request_tool("select");
  }
  return true;
}

void ZoomTool::cancel(ToolContext& context) {
  m_is_pressed = false;
  m_is_dragging = false;
}

bool ZoomTool::is_busy() const {
  return m_is_pressed;
}

ToolCursor ZoomTool::get_cursor() const {
  if(m_is_zooming_out) {
    return ToolCursor(CursorKind::ZOOM_OUT);
  }
  return ToolCursor(CursorKind::ZOOM_IN);
}

void ZoomTool::draw(const ToolContext& context, CanvasOverlay& overlay) const {
  if(!m_is_dragging || m_is_zooming_out) {
    return;
  }
  auto rect = make_rect(m_press, m_position);
  auto left = std::round(rect.get_left());
  auto top = std::round(rect.get_top());
  rect = Rect(left, top, std::round(rect.get_right()) - left,
    std::round(rect.get_bottom()) - top);
  auto shape = OverlayShape();
  shape.m_center = rect.get_center();
  shape.m_size = rect.get_size();
  shape.m_fill = FILL_COLOR;
  overlay.m_shapes.push_back(shape);
  auto corners = std::array<Point, 4>({rect.get_top_left(),
    Point(rect.get_right(), rect.get_top()), rect.get_bottom_right(),
    Point(rect.get_left(), rect.get_bottom())});
  for(auto i = std::size_t(0); i != corners.size(); ++i) {
    auto start = corners[i];
    auto end = corners[(i + 1) % corners.size()];
    auto length = distance(start, end);
    for(auto offset = DASH_OFFSET; offset < length;
        offset += 2 * DASH_LENGTH) {
      overlay.m_shapes.push_back(make_overlay_line(
        interpolate(start, end, offset / length), interpolate(start, end,
          std::min(offset + DASH_LENGTH, length) / length), LINE_WIDTH,
        OUTLINE_COLOR));
    }
  }
}
