#include <cmath>
#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <vector>
#include "Rellu/Prototype/AutoAnimate.hpp"
#include "Rellu/Text/FontLibrary.hpp"
#include "Rellu/Tools/ArtboardGrids.hpp"
#include "Rellu/Tools/ArtboardGuides.hpp"
#include "Rellu/Tools/ArtboardTool.hpp"
#include "Rellu/Tools/ArtboardViewport.hpp"
#include "Rellu/Tools/AutoPan.hpp"
#include "Rellu/Tools/ImageEditTool.hpp"
#include "Rellu/Tools/PathEditTool.hpp"
#include "Rellu/Tools/PenTool.hpp"
#include "Rellu/Tools/PrototypeTool.hpp"
#include "Rellu/Tools/SelectionBox.hpp"
#include "Rellu/Tools/SelectTool.hpp"
#include "Rellu/Tools/ShapeTool.hpp"
#include "Rellu/Tools/TextTool.hpp"
#include "Rellu/Tools/ToolManager.hpp"
#include "Rellu/Tools/ZoomTool.hpp"

using namespace Rellu;

namespace {
  constexpr auto DROP_FILL = make_color(38, 128, 235, 0.3);

  bool is_modifier(int key) {
    return key == Qt::Key_Shift || key == Qt::Key_Alt ||
      key == Qt::Key_Control || key == Qt::Key_Meta;
  }

  void add_drop_fill(const ToolContext& context, const NodeId& target,
      CanvasOverlay& overlay) {
    auto box = get_selection_box(context.get_document(), std::vector{target},
      context.get_text_measurer());
    if(!box) {
      return;
    }
    auto corners = box->get_corners();
    auto top_left = context.to_view(corners[0]);
    auto top_right = context.to_view(corners[1]);
    auto bottom_right = context.to_view(corners[2]);
    auto shape = OverlayShape();
    shape.m_center = (top_left + bottom_right) * 0.5;
    shape.m_size = Size(
      distance(top_left, top_right), distance(top_right, bottom_right));
    shape.m_angle = std::atan2(
      top_right.m_y - top_left.m_y, top_right.m_x - top_left.m_x);
    shape.m_fill = DROP_FILL;
    overlay.m_shapes.push_back(shape);
  }
}

ToolManager::ToolManager(Editor& editor)
  : ToolManager(editor, estimate_text_bounds) {}

ToolManager::ToolManager(Editor& editor, TextMeasurer measurer)
    : m_editor(&editor),
      m_hit_tester(editor.get_document(), measurer),
      m_context(editor, m_hit_tester, m_titles),
      m_tool(nullptr),
      m_has_move(false),
      m_is_panning(false),
      m_token(std::make_shared<int>(0)) {
  m_context.set_text_measurer(std::move(measurer));
  editor.get_history().set_settle_exemption(is_auto_animate_matched);
  add_tool("select", std::make_unique<SelectTool>());
  add_tool("rectangle", std::make_unique<ShapeTool>(ShapeKind::RECTANGLE));
  add_tool("ellipse", std::make_unique<ShapeTool>(ShapeKind::ELLIPSE));
  add_tool("polygon", std::make_unique<ShapeTool>(ShapeKind::POLYGON));
  add_tool("line", std::make_unique<ShapeTool>(ShapeKind::LINE));
  add_tool("pen", std::make_unique<PenTool>());
  add_tool("path_edit", std::make_unique<PathEditTool>());
  add_tool("image_edit", std::make_unique<ImageEditTool>());
  add_tool("artboard", std::make_unique<ArtboardTool>());
  add_tool("zoom", std::make_unique<ZoomTool>());
  add_tool("text", std::make_unique<TextTool>(get_default_font_library()));
  add_tool("prototype", std::make_unique<PrototypeTool>());
  m_tool = m_tools.at("select").get();
  m_name = "select";
  m_document_subscription =
    editor.get_document().subscribe([this] (const auto&) {
      m_hit_tester.set_revealed(m_editor->get_context().get_scroll_group());
      m_context.update_titles();
      update_tool();
      m_signal();
    });
  m_selection_subscription = editor.get_selection().subscribe([this] {
    update_tool();
    m_signal();
  });
  m_hit_tester.set_revealed(editor.get_context().get_scroll_group());
  m_context_subscription = editor.get_context().subscribe([this] {
    m_hit_tester.set_revealed(m_editor->get_context().get_scroll_group());
    update_tool();
    m_signal();
  });
}

ToolManager::~ToolManager() = default;

ToolContext& ToolManager::get_context() {
  return m_context;
}

const ToolContext& ToolManager::get_context() const {
  return m_context;
}

HitTester& ToolManager::get_hit_tester() {
  return m_hit_tester;
}

Tool& ToolManager::get_tool() {
  return *m_tool;
}

void ToolManager::add_tool(std::string name, std::unique_ptr<Tool> tool) {
  if(m_tools.contains(name)) {
    throw std::invalid_argument("Duplicate tool: " + name);
  }
  m_tools.emplace(std::move(name), std::move(tool));
}

bool ToolManager::has_tool(const std::string& name) const {
  return m_tools.contains(name);
}

void ToolManager::set_tool(const std::string& name) {
  auto entry = m_tools.find(name);
  if(entry == m_tools.end()) {
    throw std::out_of_range("Unknown tool: " + name);
  }
  if(name == m_name) {
    return;
  }
  m_tool->cancel(m_context);
  m_tool->leave(m_context);
  m_context.get_editor().get_history().release_settling();
  m_tool = entry->second.get();
  m_name = name;
  m_tool_signal();
  m_signal();
}

const std::string& ToolManager::get_tool_name() const {
  return m_name;
}

Subscription ToolManager::subscribe_tool(std::function<void ()> observer) {
  return m_tool_signal.subscribe(std::move(observer));
}

void ToolManager::set_view(const Matrix& view, double scale, Size size) {
  m_context.set_view(view, scale, size);
}

void ToolManager::press(const PointerEvent& event) {
  m_last_move = event;
  m_has_move = true;
  auto& history = m_context.get_editor().get_history();
  history.set_pointer(m_context.to_document(event.m_position));
  if(event.m_button == Qt::LeftButton) {
    history.hold_settling();
  }
  m_tool->press(m_context, event);
  take_request();
  if(m_context.take_passed_event()) {
    m_tool->press(m_context, event);
    take_request();
  }
  m_signal();
  auto_pan();
}

void ToolManager::move(const PointerEvent& event) {
  m_last_move = event;
  m_has_move = true;
  m_context.get_editor().get_history().set_pointer(
    m_context.to_document(event.m_position));
  m_tool->move(m_context, event);
  take_request();
  m_signal();
  auto_pan();
}

void ToolManager::release(const PointerEvent& event) {
  m_last_move = event;
  m_has_move = true;
  auto& history = m_context.get_editor().get_history();
  history.set_pointer(m_context.to_document(event.m_position));
  m_tool->release(m_context, event);
  if(event.m_button == Qt::LeftButton) {
    history.release_settling();
  }
  take_request();
  m_signal();
}

void ToolManager::double_click(const PointerEvent& event) {
  m_last_move = event;
  m_has_move = true;
  m_tool->double_click(m_context, event);
  take_request();
  if(m_context.take_passed_event()) {
    m_tool->press(m_context, event);
    take_request();
  }
  m_signal();
}

void ToolManager::leave() {
  m_has_move = false;
  m_tool->leave(m_context);
  m_signal();
}

bool ToolManager::key_press(const KeyEvent& event) {
  if(replay(event)) {
    return true;
  }
  auto is_used = m_tool->key_press(m_context, event);
  take_request();
  if(m_context.take_passed_event()) {
    is_used = m_tool->key_press(m_context, event);
    take_request();
  }
  m_signal();
  return is_used;
}

bool ToolManager::key_release(const KeyEvent& event) {
  if(replay(event)) {
    return true;
  }
  auto is_used = m_tool->key_release(m_context, event);
  take_request();
  m_signal();
  return is_used;
}

void ToolManager::cancel() {
  m_tool->cancel(m_context);
  m_context.get_editor().get_history().release_settling();
  m_signal();
}

bool ToolManager::is_busy() const {
  return m_tool->is_busy();
}

ToolCursor ToolManager::get_cursor() const {
  return m_tool->get_cursor();
}

const NodeId& ToolManager::get_drop_target() const {
  return m_drop_target;
}

void ToolManager::set_drop_target(const NodeId& target) {
  if(m_drop_target == target) {
    return;
  }
  m_drop_target = target;
  m_signal();
}

CanvasOverlay ToolManager::draw() {
  auto overlay = CanvasOverlay();
  auto highlights = std::unordered_set<NodeId>();
  auto& document = m_editor->get_document();
  auto memo = BoundsMemo(
    document, m_context.get_bounds_cache(), m_context.get_text_measurer());
  for(auto& id : m_editor->get_selection().get_nodes()) {
    if(auto node = document.find(id); node && node->get_artboard()) {
      highlights.insert(id);
    }
  }
  auto& hover = m_editor->get_context().get_hover();
  if(auto node = document.find(hover); node && node->get_artboard()) {
    highlights.insert(hover);
  }
  draw_artboard_grids(document, m_context.get_grid_settings(),
    m_context.get_view(), m_context.get_size(), overlay);
  draw_artboard_guides(m_context, overlay);
  m_titles.draw(overlay, m_context.get_scale(), highlights);
  m_context.get_flow_labels().draw(m_context, overlay);
  if(!m_drop_target.is_nil()) {
    add_drop_fill(m_context, m_drop_target, overlay);
  }
  if(m_name != "select") {
    ArtboardViewport().draw(m_context, overlay);
  }
  m_tool->draw(m_context, overlay);
  m_context.get_snap_service().draw(m_context.get_view(), overlay);
  return overlay;
}

Subscription ToolManager::subscribe(std::function<void ()> observer) {
  return m_signal.subscribe(std::move(observer));
}

bool ToolManager::replay(const KeyEvent& event) {
  if(!is_modifier(event.m_key) || !m_has_move) {
    return false;
  }
  auto replayed = m_last_move;
  replayed.m_button = Qt::NoButton;
  replayed.m_modifiers = event.m_modifiers;
  m_tool->move(m_context, replayed);
  m_signal();
  return m_tool->is_busy();
}

bool ToolManager::is_auto_panned() const {
  return m_has_move && m_last_move.m_buttons.testFlag(Qt::LeftButton) &&
    m_tool->is_busy() && AutoPan::get_step(
      m_last_move.m_position, m_context.get_size()) != Point(0, 0);
}

void ToolManager::auto_pan() {
  if(m_is_panning || !is_auto_panned()) {
    return;
  }
  m_is_panning = true;
  m_context.schedule(AutoPan::INTERVAL,
    [this, token = std::weak_ptr<int>(m_token)] {
      if(!token.lock()) {
        return;
      }
      m_is_panning = false;
      if(!is_auto_panned()) {
        return;
      }
      m_context.pan(
        AutoPan::get_step(m_last_move.m_position, m_context.get_size()));
      auto replayed = m_last_move;
      replayed.m_button = Qt::NoButton;
      move(replayed);
    });
}

void ToolManager::update_tool() {
  if(!m_tool->is_busy() && m_tool->update(m_context)) {
    take_request();
  }
}

void ToolManager::take_request() {
  if(auto name = m_context.take_tool_request(); name && has_tool(*name)) {
    set_tool(*name);
  }
}
