#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <string>
#include <vector>
#include "Rellu/Commands/ArtboardCommands.hpp"
#include "Rellu/Commands/LabeledCommand.hpp"
#include "Rellu/Tools/ArtboardViewport.hpp"
#include "Rellu/Tools/SmartGuides.hpp"

using namespace Rellu;

namespace {
  constexpr auto VIEWPORT_COLOR = make_color(38, 128, 235);
  constexpr auto GRIP_COLOR = make_color(255, 255, 255);
  constexpr auto CORNER_RADIUS = 3.0;
  constexpr auto DASH_LENGTH = 3.0;
  constexpr auto GAP_LENGTH = 4.0;
  constexpr auto LINE_WIDTH = 1.0;
  constexpr auto GRIP_LEFT = 6.0;
  constexpr auto GRIP_RIGHT = 14.0;
  constexpr auto FIRST_GRIP = 5.0;
  constexpr auto SECOND_GRIP = 8.0;

  const Artboard* find_frame(const Document& document, const NodeId& id) {
    if(auto node = document.find(id); node && node->m_header.m_is_visible) {
      return node->get_artboard();
    }
    return nullptr;
  }

  std::vector<NodeId> get_shown(const ToolContext& context) {
    auto& document = context.get_document();
    auto& editor = context.get_editor();
    auto artboards = std::vector<NodeId>();
    for(auto& id : editor.get_selection().get_nodes()) {
      if(auto node = document.find(id); node && node->get_artboard()) {
        artboards.push_back(id);
      }
    }
    if(artboards.empty()) {
      auto& focused = editor.get_context().get_artboard();
      if(auto node = document.find(focused); node && node->get_artboard()) {
        artboards.push_back(focused);
      }
    }
    return artboards;
  }

  double get_line(const ToolContext& context, const Artboard& artboard) {
    auto top = context.get_view().map(artboard.m_frame.get_top_left()).m_y;
    return std::round(top + *artboard.m_viewport_height * context.get_zoom()) -
      0.5;
  }

  void add_dashes(CanvasOverlay& overlay, Point start, double length) {
    for(auto offset = 0.0; offset < length;
        offset += DASH_LENGTH + GAP_LENGTH) {
      overlay.m_shapes.push_back(make_overlay_line(
        Point(start.m_x + offset, start.m_y),
        Point(start.m_x + std::min(offset + DASH_LENGTH, length), start.m_y),
        LINE_WIDTH, VIEWPORT_COLOR));
    }
  }
}

ArtboardViewport::ArtboardViewport()
  : m_press(0, 0),
    m_initial(0),
    m_is_applied(false) {}

NodeId ArtboardViewport::get_artboard(const ToolContext& context) const {
  if(!m_artboard.is_nil()) {
    return m_artboard;
  }
  auto& document = context.get_document();
  auto& nodes = context.get_editor().get_selection().get_nodes();
  auto shown = get_shown(context);
  if(shown.size() != 1 || (nodes.size() > 1 &&
      std::find(nodes.begin(), nodes.end(), shown.front()) != nodes.end())) {
    return NodeId();
  }
  auto artboard = find_frame(document, shown.front());
  if(!artboard || !artboard->m_viewport_height ||
      !(*artboard->m_viewport_height > 0) ||
      *artboard->m_viewport_height >= artboard->m_frame.m_height) {
    return NodeId();
  }
  return shown.front();
}

std::optional<Rect> ArtboardViewport::get_handle(
    const ToolContext& context) const {
  if(context.is_zooming()) {
    return std::nullopt;
  }
  auto id = get_artboard(context);
  auto artboard = find_frame(context.get_document(), id);
  if(!artboard || !artboard->m_viewport_height) {
    return std::nullopt;
  }
  auto is_small = context.get_zoom() < SMALL_HANDLE_ZOOM;
  auto width = is_small ? SMALL_HANDLE_WIDTH : HANDLE_WIDTH;
  auto height = is_small ? SMALL_HANDLE_HEIGHT : HANDLE_HEIGHT;
  auto left =
    std::round(context.get_view().map(artboard->m_frame.get_top_left()).m_x);
  return Rect(left - width, get_line(context, *artboard) - height / 2, width,
    height);
}

std::optional<ToolCursor> ArtboardViewport::hover(
    const ToolContext& context, Point position) const {
  if(!m_artboard.is_nil()) {
    return ToolCursor(CursorKind::RESIZE, std::numbers::pi / 2);
  }
  auto handle = get_handle(context);
  if(!handle || position.m_x < handle->get_left() ||
      position.m_x > handle->get_right() ||
      position.m_y < handle->get_top() ||
      position.m_y > handle->get_bottom()) {
    return std::nullopt;
  }
  return ToolCursor(CursorKind::RESIZE, std::numbers::pi / 2);
}

bool ArtboardViewport::press(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton || !hover(context, event.m_position)) {
    return false;
  }
  auto id = get_artboard(context);
  m_artboard = id;
  m_press = context.to_document(event.m_position);
  m_initial = *find_frame(context.get_document(), id)->m_viewport_height;
  m_is_applied = false;
  context.get_editor().get_history().seal();
  return true;
}

void ArtboardViewport::move(ToolContext& context, const PointerEvent& event) {
  auto artboard = find_frame(context.get_document(), m_artboard);
  if(!artboard) {
    return;
  }
  auto offset = std::round(context.to_document(event.m_position).m_y -
    m_press.m_y);
  auto height = std::max(
    std::min(m_initial + offset, artboard->m_frame.m_height), 1.0);
  if(artboard->m_viewport_height == height) {
    return;
  }
  auto& editor = context.get_editor();
  if(m_is_applied) {
    editor.undo();
    m_is_applied = false;
  }
  if(editor.execute(std::make_unique<LabeledCommand>("Viewport Height",
      std::make_unique<SetViewportCommand>(
        std::vector{m_artboard}, height, true)))) {
    m_is_applied = true;
  }
}

void ArtboardViewport::release(ToolContext& context) {
  if(!m_artboard.is_nil()) {
    context.get_editor().get_history().seal();
  }
  m_artboard = NodeId();
  m_is_applied = false;
}

void ArtboardViewport::cancel(ToolContext& context) {
  if(m_is_applied) {
    context.get_editor().undo();
  }
  release(context);
}

bool ArtboardViewport::is_busy() const {
  return !m_artboard.is_nil();
}

void ArtboardViewport::draw(const ToolContext& context,
    CanvasOverlay& overlay, const NodeId& faded) const {
  if(context.is_zooming()) {
    return;
  }
  auto& document = context.get_document();
  auto& view = context.get_view();
  for(auto& id : get_shown(context)) {
    auto artboard = find_frame(document, id);
    if(!artboard || !artboard->m_viewport_height ||
        !(*artboard->m_viewport_height > 0) ||
        (*artboard->m_viewport_height >= artboard->m_frame.m_height &&
          id != m_artboard)) {
      continue;
    }
    auto screen = view.map(artboard->m_frame);
    auto left = std::round(screen.m_x);
    auto line = get_line(context, *artboard);
    add_dashes(overlay, Point(left, line), screen.m_width);
    if(id != m_artboard) {
      continue;
    }
    auto center = left + screen.m_width / 2;
    auto top = screen.m_y;
    overlay.m_shapes.push_back(make_overlay_line(Point(center, top),
      Point(center, line), LINE_WIDTH, SmartGuides::DISTANCE_COLOR));
    auto scale = context.get_scale();
    if(scale > 0) {
      auto label = make_distance_label(
        format_distance(*artboard->m_viewport_height), scale);
      auto size = Point(label->width(), label->height()) / scale;
      auto right = center - SmartGuides::LABEL_OFFSET +
        SmartGuides::LABEL_PADDING;
      overlay.m_images.push_back(OverlayImage(label,
        Point(right - size.m_x, (top + line) / 2 - size.m_y / 2)));
    }
  }
  auto handle = get_handle(context);
  if(!handle) {
    return;
  }
  auto opacity = 1.0;
  if(!faded.is_nil() && faded == get_artboard(context)) {
    opacity = FADED_OPACITY;
  }
  auto fill = VIEWPORT_COLOR;
  fill.m_alpha *= opacity;
  auto tab = OverlayShape();
  tab.m_center = handle->get_center();
  tab.m_size = handle->get_size();
  tab.m_radius = CORNER_RADIUS;
  tab.m_fill = fill;
  overlay.m_shapes.push_back(tab);
  auto square = OverlayShape();
  square.m_center = Point(handle->get_center().m_x + CORNER_RADIUS / 2,
    handle->get_center().m_y);
  square.m_size = Size(handle->m_width - CORNER_RADIUS, handle->m_height);
  square.m_fill = fill;
  overlay.m_shapes.push_back(square);
  if(handle->m_width != HANDLE_WIDTH) {
    return;
  }
  auto grip = GRIP_COLOR;
  grip.m_alpha *= opacity;
  for(auto y : {FIRST_GRIP, SECOND_GRIP}) {
    overlay.m_shapes.push_back(make_overlay_line(
      Point(handle->m_x + GRIP_LEFT, handle->m_y + y),
      Point(handle->m_x + GRIP_RIGHT, handle->m_y + y), LINE_WIDTH, grip));
  }
}
