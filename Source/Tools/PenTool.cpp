#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <variant>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/CompositeCommand.hpp"
#include "Rellu/Commands/CreationCommands.hpp"
#include "Rellu/Commands/StructureCommands.hpp"
#include "Rellu/Commands/StyleCommands.hpp"
#include "Rellu/Localization/Localization.hpp"
#include "Rellu/Tools/DrawTool.hpp"
#include "Rellu/Tools/PenTool.hpp"

using namespace Rellu;

namespace {
  constexpr auto ANGLE_STEP = 15.0;
  constexpr auto LINKED_TOLERANCE = 6.0;
  constexpr auto OVERLAP_TOLERANCE = 0.1;

  bool is_shift(Qt::KeyboardModifiers modifiers) {
    return modifiers.testFlag(Qt::ShiftModifier);
  }

  bool is_alt(Qt::KeyboardModifiers modifiers) {
    return modifiers.testFlag(Qt::AltModifier);
  }

  bool is_path(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    return node && node->get_shape() &&
      std::holds_alternative<PathShape>(node->get_shape()->m_geometry);
  }

  void reverse(Contour& contour) {
    std::reverse(contour.m_anchors.begin(), contour.m_anchors.end());
    for(auto& anchor : contour.m_anchors) {
      std::swap(anchor.m_in, anchor.m_out);
    }
  }

  Point to_local(const EditablePath& path, Point point) {
    if(auto inverse = invert(path.m_transform)) {
      return inverse->map(point);
    }
    return point;
  }

  double get_degrees(Point vector) {
    if(vector == Point(0, 0)) {
      return 0;
    }
    auto degrees = std::atan2(vector.m_y, vector.m_x) * 180 / std::numbers::pi;
    return std::fmod(degrees + 360, 360);
  }

  Point snap_handle_angle(Point handle, Point center, double linked) {
    auto offset = handle - center;
    if(offset == Point(0, 0)) {
      return handle;
    }
    auto angle = get_degrees(offset);
    auto snapped = std::round(angle / ANGLE_STEP) * ANGLE_STEP;
    if(std::abs(angle - linked) < LINKED_TOLERANCE) {
      snapped = linked;
    }
    auto turn = (snapped - angle) * std::numbers::pi / 180;
    auto cosine = std::cos(turn);
    auto sine = std::sin(turn);
    return center + Point(offset.m_x * cosine - offset.m_y * sine,
      offset.m_x * sine + offset.m_y * cosine);
  }

  NodeId get_parent(const Document& document, const NodeId& id) {
    if(auto node = document.find(id)) {
      return node->m_parent;
    }
    return NodeId();
  }

  std::optional<SegmentPosition> find_inner_segment(
      const ToolContext& context, const EditablePath& path, Point position) {
    auto segment =
      find_segment(context, path, position, PenTool::SEGMENT_REACH);
    if(segment && segment->m_position.m_t > 0 &&
        segment->m_position.m_t < 1) {
      return segment;
    }
    return std::nullopt;
  }

  bool is_extendable(const EditablePath& path, const AnchorIndex& index) {
    if(index.m_contour + 1 != path.m_contours.size()) {
      return false;
    }
    auto& contour = path.m_contours[index.m_contour];
    if(index.m_anchor == 0) {
      return contour.m_is_closed || path.m_contours.size() == 1 ||
        contour.m_anchors.size() == 1;
    }
    return !contour.m_is_closed &&
      index.m_anchor + 1 == contour.m_anchors.size();
  }

  void open(Contour& contour) {
    auto& anchors = contour.m_anchors;
    auto start = anchors.front().m_point;
    contour.m_is_closed = false;
    anchors.front().m_in = start;
    while(anchors.size() > 2 && std::abs(
        anchors.back().m_point.m_x - start.m_x) <= OVERLAP_TOLERANCE &&
        std::abs(anchors.back().m_point.m_y - start.m_y) <=
          OVERLAP_TOLERANCE) {
      anchors.pop_back();
    }
    anchors.back().m_out = anchors.back().m_point;
  }

  Anchor make_tail(Contour contour, bool is_reversed) {
    if(is_reversed) {
      reverse(contour);
    }
    auto tail = contour.m_anchors.back();
    tail.m_out = tail.m_point * 2 - tail.m_in;
    return tail;
  }

  struct PathEnd {
    NodeId m_node;
    AnchorIndex m_index;
    Point m_position;
  };

  std::vector<PathEnd> get_ends(const ToolContext& context, Point point) {
    auto& document = context.get_document();
    auto ends = std::vector<PathEnd>();
    auto parent = find_drawing_parent(context, point);
    for(auto& id : document.get_children(parent)) {
      auto& header = document.get(id).m_header;
      if(!is_path(document, id) || !header.m_is_visible ||
          header.m_is_locked) {
        continue;
      }
      auto path = load_path(document, id);
      if(!path || path->m_contours.empty()) {
        continue;
      }
      auto contour = path->m_contours.size() - 1;
      auto& anchors = path->m_contours.back().m_anchors;
      if(anchors.empty()) {
        continue;
      }
      auto add = [&] (std::size_t anchor) {
        auto index = AnchorIndex(contour, anchor);
        if(is_extendable(*path, index)) {
          ends.push_back(PathEnd(id, index,
            context.get_view().map(get_anchor(*path, index).m_point)));
        }
      };
      add(0);
      if(anchors.size() > 1) {
        add(anchors.size() - 1);
      }
    }
    return ends;
  }

  std::optional<PathEnd> find_end(
      const std::vector<PathEnd>& ends, Point position, double reach) {
    for(auto i = ends.rbegin(); i != ends.rend(); ++i) {
      if(distance(i->m_position, position) <= reach) {
        return *i;
      }
    }
    return std::nullopt;
  }
}

PenTool::PenTool() noexcept
  : m_is_drawing(false),
    m_contour(0),
    m_is_reversed(false),
    m_is_dragging(false),
    m_is_dragged(false),
    m_is_closing(false),
    m_is_moving(false),
    m_is_linked(false),
    m_anchor(0),
    m_grab(0, 0),
    m_press(0, 0),
    m_is_over_end(false),
    m_is_over_anchor(false) {}

NodeId PenTool::get_path(const ToolContext& context) const {
  if(load_drawing(context)) {
    return m_node;
  }
  return NodeId();
}

void PenTool::press(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton) {
    return;
  }
  m_is_over_end = false;
  m_is_over_anchor = false;
  auto& editor = context.get_editor();
  editor.get_history().seal();
  m_is_dragging = false;
  m_is_dragged = false;
  m_is_closing = false;
  m_is_moving = false;
  m_handle = std::nullopt;
  m_press = event.m_position;
  m_modifiers = event.m_modifiers;
  auto point = context.to_document(event.m_position);
  if(auto path = load_drawing(context)) {
    auto& contour = path->m_contours[m_contour];
    auto& anchors = contour.m_anchors;
    auto view = context.get_view() * path->m_transform;
    if(anchors.size() > 1 && distance(view.map(anchors.front().m_point),
        event.m_position) <= ANCHOR_REACH) {
      contour.m_is_closed = true;
      apply(context, *path, "Close Path");
      m_anchor = 0;
      m_is_closing = true;
      m_is_dragging = true;
      return;
    }
    auto active = get_active(*path);
    m_anchor = anchors.size() - 1;
    m_is_dragging = true;
    context.get_snap_service().begin(get_parent(context.get_document(),
      path->m_node), std::vector{path->m_node});
    if(auto handle = find_handle(context, *path, std::vector{active},
        event.m_position, ANCHOR_REACH)) {
      m_anchor = handle->m_anchor.m_anchor;
      m_handle = handle->m_side;
      m_is_linked = is_symmetric(anchors[m_anchor]);
      return;
    }
    if(auto index = find_anchor(context, *path, event.m_position,
        ANCHOR_REACH); index && index->m_contour == m_contour) {
      m_anchor = index->m_anchor;
      m_selected = m_anchor;
      m_is_moving = true;
      m_grab = path->m_transform.map(anchors[m_anchor].m_point) - point;
      return;
    }
    if(auto position = find_inner_segment(context, *path, event.m_position)) {
      split_segment(path->m_contours[position->m_contour],
        position->m_position.m_segment, position->m_position.m_t);
      m_selected = std::nullopt;
      apply(context, *path, "Add Anchor Point");
      context.get_snap_service().end();
      m_is_dragging = false;
      return;
    }
    auto previous = path->m_transform.map(anchors.back().m_point);
    auto is_constrained = is_shift(event.m_modifiers);
    if(is_constrained) {
      point = previous + constrain_drag(point - previous);
    }
    point = context.get_snap_service().snap_line(
      previous, point, is_constrained, false, event.m_modifiers).m_end;
    anchors.push_back(make_anchor(to_local(*path, point)));
    m_anchor = anchors.size() - 1;
    m_selected = std::nullopt;
    apply(context, *path, "Add Anchor Point");
    return;
  }
  finish();
  auto selected = load_selected(context);
  if(selected) {
    if(auto index = find_anchor(context, *selected, event.m_position,
        ANCHOR_REACH)) {
      if(is_extendable(*selected, *index)) {
        extend(context, *selected, *index);
      }
      return;
    }
  }
  if(auto end = find_end(
      get_ends(context, point), event.m_position, ANCHOR_REACH)) {
    if(auto path = load_path(context.get_document(), end->m_node)) {
      extend(context, *path, end->m_index);
      return;
    }
  }
  if(auto path = selected) {
    if(auto position = find_segment(context, *path, event.m_position,
        SEGMENT_REACH); position && position->m_position.m_t > 0 &&
        position->m_position.m_t < 1) {
      split_segment(path->m_contours[position->m_contour],
        position->m_position.m_segment, position->m_position.m_t);
      apply(context, *path, "Add Anchor Point");
      return;
    }
  }
  start(context, point);
}

void PenTool::move(ToolContext& context, const PointerEvent& event) {
  m_hover = event.m_position;
  m_modifiers = event.m_modifiers;
  m_is_over_end = false;
  m_is_over_anchor = false;
  if(!m_is_dragging) {
    auto& snap = context.get_snap_service();
    if(m_is_drawing) {
      snap.end();
      if(auto path = load_drawing(context)) {
        m_is_over_anchor = find_anchor(
          context, *path, event.m_position, ANCHOR_REACH) ||
            find_handle(context, *path, std::vector{get_active(*path)},
              event.m_position, ANCHOR_REACH);
      }
    } else {
      auto point = context.to_document(event.m_position);
      snap.begin(find_drawing_parent(context, point), std::vector<NodeId>());
      snap.snap_point(point, SnapAxes::BOTH, event.m_modifiers);
      m_is_over_end = is_over_end(context, event.m_position);
    }
    return;
  }
  if(!event.m_buttons.testFlag(Qt::LeftButton)) {
    m_is_dragging = false;
    context.get_snap_service().end();
    if(m_is_closing) {
      edit_closed(context);
    }
    return;
  }
  if(!m_is_dragged && !is_dragged(m_press, event.m_position, DRAG_THRESHOLD)) {
    return;
  }
  m_is_dragged = true;
  drag(context, event);
}

void PenTool::release(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton || !m_is_dragging) {
    return;
  }
  if(m_is_dragged) {
    drag(context, event);
  }
  context.get_snap_service().end();
  m_is_dragging = false;
  m_is_dragged = false;
  if(m_is_closing) {
    edit_closed(context);
  }
}

void PenTool::double_click(ToolContext& context, const PointerEvent& event) {
  if(event.m_button != Qt::LeftButton) {
    return;
  }
  auto path = load_drawing(context);
  if(!path) {
    path = load_selected(context);
  }
  if(path) {
    if(auto index = find_anchor(context, *path, event.m_position,
        ANCHOR_REACH)) {
      context.get_editor().get_history().seal();
      auto& contour = path->m_contours[index->m_contour];
      set_smooth(contour, index->m_anchor,
        !is_smooth(contour.m_anchors[index->m_anchor]));
      apply(context, *path, "Convert Point Type");
      return;
    }
  }
  press(context, event);
}

void PenTool::leave(ToolContext& context) {
  m_hover = std::nullopt;
  m_is_over_end = false;
  m_is_over_anchor = false;
  if(!m_is_dragging) {
    context.get_snap_service().end();
  }
}

bool PenTool::key_press(ToolContext& context, const KeyEvent& event) {
  if(event.m_key == Qt::Key_Escape) {
    auto& editor = context.get_editor();
    if(auto path = load_drawing(context); path || m_is_dragging) {
      if(m_is_dragging) {
        context.get_snap_service().end();
      }
      auto node = m_node;
      auto is_removed = remove_point(context);
      finish();
      editor.get_history().seal();
      if(is_removed || !context.get_document().find(node)) {
        return true;
      }
      editor.get_selection().select(node);
      context.request_tool("path_edit");
      return true;
    }
    finish();
    auto& edit = editor.get_context();
    if(!edit.get_container().is_nil()) {
      edit.exit();
    } else if(!editor.get_selection().is_empty()) {
      editor.get_selection().clear();
    } else {
      context.request_tool("select");
    }
    return true;
  }
  if(event.m_key == Qt::Key_Return || event.m_key == Qt::Key_Enter) {
    return static_cast<bool>(load_drawing(context));
  }
  return false;
}

void PenTool::cancel(ToolContext& context) {
  if(m_is_dragging) {
    context.get_snap_service().end();
  }
  remove_point(context);
  finish();
  context.get_editor().get_history().seal();
}

bool PenTool::is_busy() const {
  return m_is_dragging;
}

ToolCursor PenTool::get_cursor() const {
  if(m_is_over_anchor) {
    return ToolCursor();
  }
  if(m_is_over_end) {
    return ToolCursor(CursorKind::PEN_EXTEND);
  }
  return ToolCursor(CursorKind::PEN);
}

bool PenTool::remove_point(ToolContext& context) {
  auto path = load_drawing(context);
  if(!path || path->m_contours.size() != 1 ||
      path->m_contours.front().m_anchors.size() != 1) {
    return false;
  }
  auto commands = std::vector<std::unique_ptr<Command>>();
  commands.push_back(std::make_unique<DeleteCommand>(std::vector{m_node}));
  auto& editor = context.get_editor();
  editor.get_history().seal();
  editor.execute(std::make_unique<CompositeCommand>(
    "Cancel Path Drawing", std::move(commands)));
  return true;
}

void PenTool::edit_closed(ToolContext& context) {
  auto node = m_node;
  auto contour = m_contour;
  finish();
  auto& editor = context.get_editor();
  editor.get_history().seal();
  if(!context.get_document().find(node)) {
    return;
  }
  editor.get_selection().select(node);
  context.hand_anchors(node, std::vector{AnchorIndex(contour, 0)});
  context.request_tool("path_edit");
}

bool PenTool::is_over_end(const ToolContext& context, Point position) const {
  if(auto selected = load_selected(context)) {
    if(auto index =
        find_anchor(context, *selected, position, ANCHOR_REACH)) {
      return is_extendable(*selected, *index);
    }
  }
  return static_cast<bool>(find_end(get_ends(context,
    context.to_document(position)), position, ANCHOR_REACH));
}

void PenTool::draw(const ToolContext& context, CanvasOverlay& overlay) const {
  if(auto path = load_drawing(context)) {
    auto& contour = path->m_contours[m_contour];
    auto active = get_active(*path);
    auto hover = std::optional<Point>();
    if(!m_is_dragging) {
      hover = m_hover;
    }
    draw_path(context, *path, std::vector{active}, std::vector{active},
      hover, ANCHOR_REACH, std::nullopt, overlay);
    if(m_is_dragging || !m_hover) {
      return;
    }
    if(auto position = find_inner_segment(context, *path, *m_hover)) {
      if(!find_anchor(context, *path, *m_hover, ANCHOR_REACH)) {
        auto width = 0.0;
        if(auto shape =
            context.get_document().get(path->m_node).get_shape(); shape &&
              shape->m_style.m_stroke &&
              shape->m_style.m_stroke->m_is_enabled) {
          width = shape->m_style.m_stroke->m_width;
        }
        draw_new_anchor(position->m_position.m_point,
          width / 2 * context.get_zoom(), overlay);
      }
      return;
    }
    if(contour.m_is_closed) {
      return;
    }
    auto view = transform(contour, context.get_view() * path->m_transform);
    auto& last = view.m_anchors.back();
    auto target = *m_hover;
    if(is_shift(m_modifiers)) {
      target = last.m_point + constrain_drag(target - last.m_point);
    }
    auto end = make_anchor(target);
    if(view.m_anchors.size() > 1 && distance(view.m_anchors.front().m_point,
        *m_hover) <= ANCHOR_REACH) {
      end = view.m_anchors.front();
    }
    draw_path_curve(last, end, overlay);
    return;
  }
  auto selected = load_selected(context);
  if(selected) {
    draw_path(context, *selected, std::vector<AnchorIndex>(),
      std::vector<AnchorIndex>(), std::nullopt, ANCHOR_REACH, std::nullopt,
      overlay);
  }
  if(!m_hover) {
    return;
  }
  auto ends = get_ends(context, context.to_document(*m_hover));
  auto hovered = find_end(ends, *m_hover, ANCHOR_REACH);
  for(auto& end : ends) {
    if(!selected || end.m_node != selected->m_node) {
      draw_path_anchor(end.m_position, hovered &&
        hovered->m_node == end.m_node && hovered->m_index == end.m_index,
        overlay);
    }
  }
}

std::optional<EditablePath> PenTool::load_drawing(
    const ToolContext& context) const {
  if(!m_is_drawing) {
    return std::nullopt;
  }
  auto& document = context.get_document();
  if(!is_path(document, m_node)) {
    return std::nullopt;
  }
  auto path = load_path(document, m_node);
  if(!path || m_contour >= path->m_contours.size()) {
    return std::nullopt;
  }
  auto& contour = path->m_contours[m_contour];
  if(contour.m_anchors.empty() || (contour.m_is_closed && !m_is_closing)) {
    return std::nullopt;
  }
  if(m_is_reversed) {
    reverse(contour);
  }
  if(!contour.m_is_closed && m_tail &&
      m_tail->m_point == contour.m_anchors.back().m_point) {
    contour.m_anchors.back() = *m_tail;
  }
  return path;
}

std::optional<EditablePath> PenTool::load_selected(
    const ToolContext& context) const {
  auto& document = context.get_document();
  auto& nodes = context.get_editor().get_selection().get_nodes();
  if(nodes.size() != 1 || !is_path(document, nodes.front())) {
    return std::nullopt;
  }
  return load_path(document, nodes.front());
}

void PenTool::apply(ToolContext& context, const EditablePath& path,
    const std::string& label) {
  if(m_is_drawing && path.m_node == m_node) {
    m_is_reversed = false;
    auto& contour = path.m_contours[m_contour];
    if(contour.m_is_closed) {
      m_tail = std::nullopt;
    } else {
      m_tail = contour.m_anchors.back();
    }
  }
  context.get_editor().merge(make_path_command(label, path));
}

void PenTool::extend(ToolContext& context, const EditablePath& path,
    const AnchorIndex& index) {
  auto& editor = context.get_editor();
  if(path.m_contours[index.m_contour].m_is_closed) {
    auto opened = path;
    open(opened.m_contours[index.m_contour]);
    auto alignment = StrokeEdit();
    alignment.m_alignment = StrokeAlignment::CENTER;
    auto commands = std::vector<std::unique_ptr<Command>>();
    commands.push_back(std::make_unique<SetStrokeCommand>(
      std::vector{path.m_node}, alignment));
    commands.push_back(make_path_command("Extend Path", opened));
    editor.get_selection().select(path.m_node);
    editor.execute(std::make_unique<CompositeCommand>(
      "Extend Path", std::move(commands)));
    m_is_drawing = true;
    m_node = path.m_node;
    m_contour = index.m_contour;
    m_is_reversed = false;
    m_tail = make_tail(opened.m_contours[index.m_contour], m_is_reversed);
    return;
  }
  m_is_drawing = true;
  m_node = path.m_node;
  m_contour = index.m_contour;
  m_is_reversed = index.m_anchor == 0 &&
    path.m_contours[index.m_contour].m_anchors.size() > 1;
  m_tail = make_tail(path.m_contours[index.m_contour], m_is_reversed);
  editor.get_selection().select(path.m_node);
  editor.get_history().record("Extend Path", nullptr, nullptr);
}

void PenTool::start(ToolContext& context, Point point) {
  auto& document = context.get_document();
  auto parent = find_drawing_parent(context, point);
  auto& snap = context.get_snap_service();
  snap.begin(parent, std::vector<NodeId>());
  point = snap.snap_point(point, SnapAxes::BOTH, m_modifiers);
  auto inverse = invert(get_world_transform(document, parent));
  if(!inverse) {
    return;
  }
  auto outline = Path();
  outline.move_to(inverse->map(point));
  auto header = NodeHeader();
  header.m_id = generate_node_id();
  header.m_name = make_node_name(
    document, std::string(localize("name", "Path")) + ' ');
  auto id = header.m_id;
  auto shape = Shape(PathShape(Shared(std::move(outline)), FillRule::NON_ZERO),
    make_default_path_style());
  auto commands = std::vector<std::unique_ptr<Command>>();
  commands.push_back(std::make_unique<InsertNodeCommand>(
    "Draw Path", parent, std::move(header), std::move(shape)));
  if(auto index = get_stack_index(document, parent, id, point)) {
    commands.push_back(
      std::make_unique<ReparentCommand>(std::vector{id}, parent, *index));
  }
  if(!context.get_editor().execute(
      std::make_unique<CompositeCommand>("Draw Path", std::move(commands)))) {
    return;
  }
  m_is_drawing = true;
  m_node = id;
  m_contour = 0;
  m_is_reversed = false;
  m_tail = std::nullopt;
  m_anchor = 0;
  m_is_dragging = true;
}

void PenTool::drag(ToolContext& context, const PointerEvent& event) {
  auto path = load_drawing(context);
  if(!path) {
    m_is_dragging = false;
    return;
  }
  auto& contour = path->m_contours[m_contour];
  if(m_anchor >= contour.m_anchors.size()) {
    m_is_dragging = false;
    return;
  }
  if(m_is_moving) {
    move_anchor(context, *path, event);
    return;
  } else if(m_handle) {
    move_control_point(context, *path, event);
    return;
  }
  auto& anchor = contour.m_anchors[m_anchor];
  auto center = path->m_transform.map(anchor.m_point);
  auto handle = context.to_document(event.m_position);
  if(is_shift(event.m_modifiers)) {
    auto linked =
      get_degrees(path->m_transform.map(anchor.m_in) - center) + 180;
    if(linked > 360) {
      linked -= 360;
    }
    handle = snap_handle_angle(handle, center, linked);
  }
  auto local = to_local(*path, handle);
  auto mirror = anchor.m_point * 2 - local;
  if(!is_alt(event.m_modifiers)) {
    anchor.m_out = local;
    anchor.m_in = mirror;
  } else if(m_is_closing) {
    anchor.m_in = mirror;
  } else {
    anchor.m_out = local;
  }
  if(m_is_closing) {
    apply(context, *path, "Close Path");
  } else if(m_anchor == 0) {
    apply(context, *path, "Draw Path");
  } else {
    apply(context, *path, "Add Anchor Point");
  }
}

void PenTool::move_anchor(ToolContext& context, EditablePath& path,
    const PointerEvent& event) {
  auto& anchor = path.m_contours[m_contour].m_anchors[m_anchor];
  auto target = context.get_snap_service().snap_point(
    context.to_document(event.m_position) + m_grab, SnapAxes::BOTH,
    event.m_modifiers);
  auto delta = to_local(path, target) - anchor.m_point;
  anchor.m_point = anchor.m_point + delta;
  anchor.m_in = anchor.m_in + delta;
  anchor.m_out = anchor.m_out + delta;
  apply(context, path, "Move Anchor Point");
}

void PenTool::move_control_point(ToolContext& context, EditablePath& path,
    const PointerEvent& event) {
  auto& anchor = path.m_contours[m_contour].m_anchors[m_anchor];
  auto center = path.m_transform.map(anchor.m_point);
  auto handle = context.to_document(event.m_position);
  if(is_shift(event.m_modifiers)) {
    auto opposite = *m_handle == HandleSide::IN ? anchor.m_out : anchor.m_in;
    auto linked =
      get_degrees(path.m_transform.map(opposite) - center) + 180;
    if(linked > 360) {
      linked -= 360;
    }
    handle = snap_handle_angle(handle, center, linked);
  }
  move_handle(anchor, *m_handle, to_local(path, handle),
    m_is_linked && !is_alt(event.m_modifiers));
  apply(context, path, "Move Control Point");
}

AnchorIndex PenTool::get_active(const EditablePath& path) const {
  auto count = path.m_contours[m_contour].m_anchors.size();
  if(m_is_dragging && m_anchor < count) {
    return AnchorIndex(m_contour, m_anchor);
  } else if(m_selected && *m_selected < count) {
    return AnchorIndex(m_contour, *m_selected);
  }
  return AnchorIndex(m_contour, count - 1);
}

void PenTool::finish() {
  m_is_drawing = false;
  m_is_reversed = false;
  m_tail = std::nullopt;
  m_is_dragging = false;
  m_is_dragged = false;
  m_is_closing = false;
  m_is_moving = false;
  m_handle = std::nullopt;
  m_selected = std::nullopt;
}
