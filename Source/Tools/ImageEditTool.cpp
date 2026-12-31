#include <algorithm>
#include <cmath>
#include <utility>
#include <variant>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Components.hpp"
#include "Rellu/Commands/Locks.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Geometry/Path.hpp"
#include "Rellu/Scene/PaintConverter.hpp"
#include "Rellu/Tools/ImageEditTool.hpp"
#include "Rellu/Tools/PathPoints.hpp"

using namespace Rellu;

namespace {
  constexpr auto FRAME_COLOR = make_color(38, 128, 235);
  constexpr auto CONTEXT_COLOR = make_color(38, 128, 235, 0.2);
  constexpr auto SHAPE_COLOR = make_color(162, 162, 162);
  constexpr auto HANDLE_FILL = make_color(255, 255, 255);
  constexpr auto LINE_WIDTH = 1.0;

  bool is_translation(const Matrix& matrix) {
    return matrix.m_a == 1 && matrix.m_b == 0 && matrix.m_c == 0 &&
      matrix.m_d == 1;
  }

  Point map_vector(const Matrix& matrix, Point vector) {
    return matrix.map(vector) - matrix.map(Point(0, 0));
  }

  Rect translate(const Rect& rect, Point delta) {
    return Rect(rect.m_x + delta.m_x, rect.m_y + delta.m_y, rect.m_width,
      rect.m_height);
  }

  bool is_left(Handle handle) {
    return handle == Handle::TOP_LEFT || handle == Handle::LEFT ||
      handle == Handle::BOTTOM_LEFT;
  }

  bool is_right(Handle handle) {
    return handle == Handle::TOP_RIGHT || handle == Handle::RIGHT ||
      handle == Handle::BOTTOM_RIGHT;
  }

  bool is_top(Handle handle) {
    return handle == Handle::TOP_LEFT || handle == Handle::TOP ||
      handle == Handle::TOP_RIGHT;
  }

  bool is_bottom(Handle handle) {
    return handle == Handle::BOTTOM_LEFT || handle == Handle::BOTTOM ||
      handle == Handle::BOTTOM_RIGHT;
  }

  SnapSide get_side(
      bool is_start, bool is_end, bool is_proportional, bool is_centered) {
    if(!is_start && !is_end) {
      return is_proportional ? SnapSide::CENTER : SnapSide::NONE;
    } else if(is_centered) {
      return SnapSide::CENTER;
    }
    return is_start ? SnapSide::START : SnapSide::END;
  }

  Rect snap_frame(ToolContext& context, const Rect& frame, Handle handle,
      Point origin, bool is_proportional, bool is_centered,
      Qt::KeyboardModifiers modifiers) {
    auto is_flipped_x = frame.m_width < 0;
    auto is_flipped_y = frame.m_height < 0;
    auto box = Rect(frame.m_x + std::min(frame.m_width, 0.0) + origin.m_x,
      frame.m_y + std::min(frame.m_height, 0.0) + origin.m_y,
      std::abs(frame.m_width), std::abs(frame.m_height));
    auto aspect = std::optional<Size>();
    if(is_proportional) {
      aspect = box.get_size();
    }
    auto is_start_x = is_flipped_x ? is_right(handle) : is_left(handle);
    auto is_end_x = is_flipped_x ? is_left(handle) : is_right(handle);
    auto is_start_y = is_flipped_y ? is_bottom(handle) : is_top(handle);
    auto is_end_y = is_flipped_y ? is_top(handle) : is_bottom(handle);
    auto snapped = context.get_snap_service().snap_box(box,
      get_side(is_start_x, is_end_x, is_proportional, is_centered),
      get_side(is_start_y, is_end_y, is_proportional, is_centered), aspect,
      modifiers);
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

  SnapAxes get_axes(Handle handle) {
    if(handle == Handle::LEFT || handle == Handle::RIGHT) {
      return SnapAxes::HORIZONTAL;
    } else if(handle == Handle::TOP || handle == Handle::BOTTOM) {
      return SnapAxes::VERTICAL;
    }
    return SnapAxes::BOTH;
  }

  Point cover(
      const Rect& frame, Handle handle, Point point, bool is_centered) {
    auto extend = [&] (double value, double start, double length,
        double ratio, bool is_start) {
      auto anchor = start + length / 2;
      auto reach = length / 2;
      if(!is_centered) {
        anchor = is_start ? start + length : start;
        reach = length;
      }
      auto offset = value - anchor;
      return anchor +
        std::copysign(std::max(std::abs(offset), ratio * reach), offset);
    };
    auto axes = get_axes(handle);
    auto center = frame.get_center();
    if(axes == SnapAxes::HORIZONTAL && frame.m_height > 0) {
      auto ratio = 2 * std::abs(point.m_y - center.m_y) / frame.m_height;
      point.m_x = extend(
        point.m_x, frame.m_x, frame.m_width, ratio, is_left(handle));
    } else if(axes == SnapAxes::VERTICAL && frame.m_width > 0) {
      auto ratio = 2 * std::abs(point.m_x - center.m_x) / frame.m_width;
      point.m_y = extend(
        point.m_y, frame.m_y, frame.m_height, ratio, is_top(handle));
    }
    return point;
  }

  std::optional<Handle> find_frame_handle(
      const ToolContext& context, const SelectionBox& box, Point position) {
    for(auto handle : HANDLES) {
      auto point =
        context.to_view(box.m_transform.map(box.get_point(handle)));
      if(distance(point, position) <= HandleLayout::HANDLE_REACH) {
        return handle;
      }
    }
    return std::nullopt;
  }

  std::string get_nudge_label(int key) {
    if(key == Qt::Key_Left) {
      return "Nudge Left";
    } else if(key == Qt::Key_Right) {
      return "Nudge Right";
    } else if(key == Qt::Key_Up) {
      return "Nudge Up";
    }
    return "Nudge Down";
  }

  bool is_arrow(int key) {
    return key == Qt::Key_Left || key == Qt::Key_Right ||
      key == Qt::Key_Up || key == Qt::Key_Down;
  }
}

bool Rellu::is_image_editable(const Document& document, const NodeId& id) {
  auto node = find_rendered_node(document, id);
  if(!node || !node->m_header.m_is_visible || is_locked_node(document, id)) {
    return false;
  }
  auto shape = node->get_shape();
  if(!shape || shape->m_video ||
      std::holds_alternative<LineShape>(shape->m_geometry) ||
      !std::holds_alternative<ImageFill>(shape->m_style.m_fill)) {
    return false;
  }
  auto parent = document.get(id).m_parent;
  while(!parent.is_nil()) {
    auto container = find_rendered_node(document, parent);
    if(container && container->get_shape()) {
      return false;
    }
    parent = document.get(parent).m_parent;
  }
  return true;
}

ImageEditTool::ImageEditTool()
  : m_gesture(Gesture::NONE),
    m_angle(0),
    m_press(0, 0),
    m_press_document(0, 0),
    m_is_applied(false),
    m_nudge_count(0),
    m_token(std::make_shared<int>(0)) {}

std::optional<SelectionBox> ImageEditTool::get_box(
    const ToolContext& context) const {
  if(auto placement = load(context)) {
    return SelectionBox(placement->m_frame, placement->m_transform);
  }
  return std::nullopt;
}

void ImageEditTool::press(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton) {
    return;
  }
  finish(context);
  auto placement = load(context);
  if(!placement) {
    exit(context);
    context.pass_event();
    return;
  }
  auto point = context.to_document(event.m_position);
  auto handle = find_frame_handle(context, SelectionBox(placement->m_frame,
    placement->m_transform), event.m_position);
  if(!handle) {
    auto inverse = invert(placement->m_transform);
    if(!inverse || !placement->m_frame.contains(inverse->map(point))) {
      exit(context);
      context.pass_event();
      return;
    }
  }
  context.get_editor().get_history().seal();
  context.get_snap_service().begin_within(placement->m_target.m_node);
  m_target = placement->m_target;
  m_base = std::move(placement);
  m_handle = handle;
  m_press = event.m_position;
  m_press_document = point;
  m_gesture = Gesture::PENDING;
}

void ImageEditTool::move(ToolContext& context, const PointerEvent& event) {
  if(m_gesture == Gesture::NONE) {
    m_hover = std::nullopt;
    auto placement = load(context);
    if(!placement) {
      exit(context);
      return;
    }
    m_target = placement->m_target;
    auto box = SelectionBox(placement->m_frame, placement->m_transform);
    m_hover = find_frame_handle(context, box, event.m_position);
    if(m_hover) {
      auto offset = context.to_view(box.m_transform.map(
        box.get_point(*m_hover))) - context.to_view(box.get_center());
      m_angle = std::atan2(offset.m_y, offset.m_x);
    }
    return;
  }
  if(!event.m_buttons.testFlag(Qt::LeftButton)) {
    finish(context);
    return;
  }
  if(m_gesture == Gesture::PENDING) {
    if(!is_dragged(m_press, event.m_position, DRAG_THRESHOLD)) {
      return;
    }
    m_gesture = Gesture::DRAG;
  }
  if(m_handle) {
    drag_handle(context, event);
  } else {
    drag_image(context, event);
  }
}

void ImageEditTool::release(ToolContext& context, const PointerEvent& event) {
  if(event.m_button == Qt::LeftButton) {
    finish(context);
  }
}

void ImageEditTool::double_click(
    ToolContext& context, const PointerEvent& event) {
  press(context, event);
}

void ImageEditTool::leave(ToolContext& context) {
  m_hover = std::nullopt;
}

bool ImageEditTool::key_press(ToolContext& context, const KeyEvent& event) {
  if(event.m_key == Qt::Key_Escape) {
    if(m_gesture != Gesture::NONE) {
      cancel(context);
    } else {
      exit(context);
    }
    return true;
  } else if(event.m_key == Qt::Key_Return || event.m_key == Qt::Key_Enter) {
    return true;
  } else if(!is_arrow(event.m_key)) {
    return false;
  }
  if(m_gesture == Gesture::NONE &&
      !event.m_modifiers.testFlag(Qt::AltModifier)) {
    nudge(context, event.m_key,
      event.m_modifiers.testFlag(Qt::ShiftModifier));
  }
  return true;
}

bool ImageEditTool::key_release(ToolContext& context, const KeyEvent& event) {
  return is_arrow(event.m_key);
}

void ImageEditTool::cancel(ToolContext& context) {
  if(m_is_applied) {
    context.get_editor().undo();
    m_is_applied = false;
  }
  finish(context);
  m_target = std::nullopt;
}

bool ImageEditTool::update(ToolContext& context) {
  if(find_target(context)) {
    return false;
  }
  exit(context);
  return true;
}

bool ImageEditTool::is_busy() const {
  return m_gesture != Gesture::NONE;
}

ToolCursor ImageEditTool::get_cursor() const {
  if(m_gesture == Gesture::NONE && m_hover) {
    return ToolCursor(CursorKind::RESIZE, m_angle);
  } else if(m_gesture != Gesture::NONE && m_handle) {
    return ToolCursor(CursorKind::RESIZE, m_angle);
  }
  return ToolCursor();
}

void ImageEditTool::draw(
    const ToolContext& context, CanvasOverlay& overlay) const {
  auto placement = load(context);
  if(!placement || context.is_zooming()) {
    return;
  }
  auto& shape = placement->m_target.m_shape;
  auto outline = to_path(shape.m_geometry);
  auto bounds = get_bounds(outline);
  auto view = context.get_view() * placement->m_transform;
  if(auto ghost = get_ghost(placement->m_image)) {
    auto image = OverlayImage(ghost);
    image.m_transform = view * get_image_transform(
      std::get<ImageFill>(shape.m_style.m_fill), bounds, ghost->size());
    overlay.m_images.push_back(std::move(image));
  }
  draw_path_outline(transform(make_rectangle(
    unite(bounds, placement->m_frame)), view), CONTEXT_COLOR, overlay);
  draw_path_outline(transform(outline, view), SHAPE_COLOR, overlay);
  draw_path_outline(transform(
    make_rectangle(placement->m_frame), view), FRAME_COLOR, overlay);
  if(m_gesture == Gesture::DRAG) {
    return;
  }
  auto box = SelectionBox(placement->m_frame, placement->m_transform);
  for(auto handle : HANDLES) {
    auto side = 2 * HandleLayout::HANDLE_OUTER_RADIUS;
    overlay.m_shapes.push_back(OverlayShape(
      context.to_view(box.m_transform.map(box.get_point(handle))),
      Size(side, side), 0, HandleLayout::HANDLE_OUTER_RADIUS,
      handle == m_hover ? FRAME_COLOR : HANDLE_FILL, FRAME_COLOR,
      LINE_WIDTH));
  }
}

std::optional<ImageEditTool::Target> ImageEditTool::find_target(
    const ToolContext& context) const {
  auto& document = context.get_document();
  auto& nodes = context.get_editor().get_selection().get_nodes();
  if(nodes.size() != 1 || !is_image_editable(document, nodes.front())) {
    return std::nullopt;
  }
  auto& id = nodes.front();
  auto& node = *find_rendered_node(document, id);
  auto target = Target(id, *node.get_shape(), get_transform(document, id),
    node.m_header.m_opacity);
  if(!m_target || m_target->m_node != id) {
    return target;
  }
  auto shape = m_target->m_shape;
  shape.m_style.m_fill = target.m_shape.m_style.m_fill;
  if(m_target->m_transform != target.m_transform ||
      m_target->m_opacity != target.m_opacity || shape != target.m_shape) {
    return std::nullopt;
  }
  return target;
}

std::optional<ImageEditTool::Placement> ImageEditTool::load(
    const ToolContext& context) const {
  auto target = find_target(context);
  if(!target) {
    return std::nullopt;
  }
  auto& document = context.get_document();
  auto& fill = std::get<ImageFill>(target->m_shape.m_style.m_fill);
  auto image = PaintConverter(document).get_image(fill.m_image);
  auto bounds = get_bounds(to_path(target->m_shape.m_geometry));
  if(!image || !(bounds.m_width > 0) || !(bounds.m_height > 0)) {
    return std::nullopt;
  }
  auto natural = get_default_image_bounds(fill, bounds, image->get_size());
  auto width = natural.m_width * fill.m_scale * fill.m_horizontal_scale;
  auto height = natural.m_height * fill.m_scale * fill.m_vertical_scale;
  auto center = natural.get_center() + Point(
    fill.m_offset.m_x * natural.m_width, fill.m_offset.m_y * natural.m_height);
  auto is_proportional = fill.m_scale_behavior == ScaleBehavior::COVER ||
    find_rendered_header(document, target->m_node)->m_aspect_lock;
  auto transform = get_world_transform(document, target->m_node);
  return Placement(std::move(*target), std::move(image), transform, natural,
    Rect(center.m_x - width / 2, center.m_y - height / 2, width, height),
    is_proportional);
}

std::shared_ptr<const QImage> ImageEditTool::get_ghost(
    const std::shared_ptr<const ImageSource>& image) const {
  if(m_ghost_source == image) {
    return m_ghost;
  }
  m_ghost_source = image;
  m_ghost = nullptr;
  auto source = image->get_premultiplied();
  if(!source || source->isNull()) {
    return nullptr;
  }
  auto ghost = *source;
  if(std::max(ghost.width(), ghost.height()) > GHOST_SIZE) {
    ghost = ghost.scaled(GHOST_SIZE, GHOST_SIZE, Qt::KeepAspectRatio,
      Qt::SmoothTransformation);
  }
  ghost.convertTo(QImage::Format_RGBA8888_Premultiplied);
  for(auto y = 0; y != ghost.height(); ++y) {
    auto line = ghost.scanLine(y);
    std::transform(line, line + 4 * ghost.width(), line,
      [] (auto value) {
        return static_cast<uchar>(std::lround(value * GHOST_OPACITY));
      });
  }
  m_ghost = std::make_shared<const QImage>(std::move(ghost));
  return m_ghost;
}

void ImageEditTool::drag_image(
    ToolContext& context, const PointerEvent& event) {
  auto inverse = invert(m_base->m_transform);
  if(!inverse) {
    return;
  }
  auto delta = context.to_document(event.m_position) - m_press_document;
  delta = context.get_snap_service().snap_move(
    m_base->m_transform.map(m_base->m_frame), delta,
    event.m_modifiers & Qt::ControlModifier);
  apply(context, *m_base, translate(
    m_base->m_frame, map_vector(*inverse, delta)), "Bitmap Fill Move");
}

void ImageEditTool::drag_handle(
    ToolContext& context, const PointerEvent& event) {
  auto& transform = m_base->m_transform;
  auto inverse = invert(transform);
  if(!inverse) {
    return;
  }
  auto& snap = context.get_snap_service();
  auto is_proportional = m_base->m_is_proportional ||
    event.m_modifiers.testFlag(Qt::ShiftModifier);
  auto is_centered = event.m_modifiers.testFlag(Qt::AltModifier);
  auto box = SelectionBox(m_base->m_frame, transform);
  auto point = transform.map(box.get_point(*m_handle)) +
    context.to_document(event.m_position) - m_press_document;
  auto is_placed = is_translation(transform);
  auto is_box_snapped = is_placed && (is_proportional || is_centered);
  if(!is_box_snapped) {
    point = snap.snap_point(point,
      is_placed ? get_axes(*m_handle) : SnapAxes::BOTH, event.m_modifiers);
  }
  auto end = inverse->map(point);
  if(is_proportional) {
    end = cover(m_base->m_frame, *m_handle, end, is_centered);
  }
  auto frame = resize(m_base->m_frame, *m_handle, end, is_proportional,
    is_centered, true, 0);
  if(is_box_snapped && frame.m_width != 0 && frame.m_height != 0) {
    frame = snap_frame(context, frame, *m_handle,
      Point(transform.m_tx, transform.m_ty), is_proportional, is_centered,
      event.m_modifiers);
  } else if(is_placed) {
    snap.place(transform.map(frame));
  }
  apply(context, *m_base, frame, "Bitmap Fill Resize");
}

void ImageEditTool::nudge(ToolContext& context, int key, bool is_large) {
  auto placement = load(context);
  if(!placement) {
    exit(context);
    context.pass_event();
    return;
  }
  auto inverse = invert(placement->m_transform);
  if(!inverse) {
    return;
  }
  m_target = placement->m_target;
  auto step = is_large ? LARGE_NUDGE : NUDGE;
  auto delta = Point(0, 0);
  if(key == Qt::Key_Left) {
    delta.m_x = -step;
  } else if(key == Qt::Key_Right) {
    delta.m_x = step;
  } else if(key == Qt::Key_Up) {
    delta.m_y = -step;
  } else {
    delta.m_y = step;
  }
  auto frame = translate(placement->m_frame, map_vector(*inverse, delta));
  apply(context, *placement, frame, get_nudge_label(key));
  m_is_applied = false;
  show_guides(context, placement->m_transform.map(frame));
}

void ImageEditTool::show_guides(ToolContext& context, const Rect& bounds) {
  auto& snap = context.get_snap_service();
  snap.begin_within(m_target->m_node);
  snap.show_alignment(bounds);
  auto count = ++m_nudge_count;
  context.schedule(NUDGE_DISPLAY_DELAY,
    [this, &context, token = std::weak_ptr<int>(m_token), count] {
      if(token.lock() && count == m_nudge_count) {
        finish(context);
      }
    });
}

void ImageEditTool::apply(ToolContext& context, const Placement& placement,
    const Rect& frame, std::string label) {
  auto& natural = placement.m_default;
  auto fill =
    std::get<ImageFill>(placement.m_target.m_shape.m_style.m_fill);
  auto center = frame.get_center() - natural.get_center();
  fill.m_offset =
    Point(center.m_x / natural.m_width, center.m_y / natural.m_height);
  if(frame.get_size() != placement.m_frame.get_size()) {
    auto width = std::max(
      std::abs(frame.m_width) / natural.m_width, MINIMUM_SCALE);
    auto height = std::max(
      std::abs(frame.m_height) / natural.m_height, MINIMUM_SCALE);
    if(fill.m_scale_behavior == ScaleBehavior::COVER) {
      fill.m_scale = width / fill.m_horizontal_scale;
    } else {
      fill.m_horizontal_scale = width / fill.m_scale;
      fill.m_vertical_scale = height / fill.m_scale;
    }
    if(frame.m_width < 0) {
      fill.m_is_flipped_horizontally = !fill.m_is_flipped_horizontally;
    }
    if(frame.m_height < 0) {
      fill.m_is_flipped_vertically = !fill.m_is_flipped_vertically;
    }
  }
  m_is_applied = static_cast<bool>(
    context.get_editor().merge(std::make_unique<SetFillCommand>(
      std::vector{placement.m_target.m_node}, std::move(fill),
      std::move(label))));
}

void ImageEditTool::finish(ToolContext& context) {
  ++m_nudge_count;
  context.get_snap_service().end();
  if(m_gesture == Gesture::NONE) {
    return;
  }
  if(m_is_applied) {
    context.get_editor().get_history().seal();
  }
  m_gesture = Gesture::NONE;
  m_base = std::nullopt;
  m_handle = std::nullopt;
  m_is_applied = false;
}

void ImageEditTool::exit(ToolContext& context) {
  finish(context);
  m_target = std::nullopt;
  m_hover = std::nullopt;
  m_ghost_source = nullptr;
  m_ghost = nullptr;
  context.request_tool("select");
}
