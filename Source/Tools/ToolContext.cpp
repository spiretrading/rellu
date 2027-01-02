#include <algorithm>
#include <cmath>
#include <utility>
#include "Rellu/Commands/RepeatGridCommands.hpp"
#include "Rellu/Tools/SmartGuides.hpp"
#include "Rellu/Tools/ToolContext.hpp"

using namespace Rellu;

ToolContext::ToolContext(
    Editor& editor, HitTester& hit_tester, ArtboardTitles& titles)
    : m_editor(&editor),
      m_hit_tester(&hit_tester),
      m_titles(&titles),
      m_flow_labels(std::make_unique<FlowLabels>()),
      m_default_snap_service(std::make_unique<SmartGuides>(*this)),
      m_snap_service(m_default_snap_service.get()),
      m_measurer(estimate_text_bounds),
      m_rich_text_face_finder(find_named_face),
      m_rich_text_encoder(encode_known_code_page),
      m_scale(1),
      m_size(0, 0),
      m_is_event_passed(false),
      m_revision(0),
      m_is_padding_hint_enabled(false),
      m_is_zooming(false) {
  m_subscription = editor.get_document().subscribe([this] (const auto&) {
    ++m_revision;
  });
}

Editor& ToolContext::get_editor() const {
  return *m_editor;
}

Document& ToolContext::get_document() const {
  return m_editor->get_document();
}

HitTester& ToolContext::get_hit_tester() const {
  return *m_hit_tester;
}

ArtboardTitles& ToolContext::get_titles() const {
  return *m_titles;
}

FlowLabels& ToolContext::get_flow_labels() const {
  return *m_flow_labels;
}

SnapService& ToolContext::get_snap_service() const {
  return *m_snap_service;
}

void ToolContext::set_snap_service(SnapService& service) {
  m_snap_service = &service;
}

const TextMeasurer& ToolContext::get_text_measurer() const {
  return m_measurer;
}

void ToolContext::set_text_measurer(TextMeasurer measurer) {
  m_measurer = std::move(measurer);
  m_bounds_cache.clear();
  ++m_revision;
}

BoundsCache& ToolContext::get_bounds_cache() const {
  return m_bounds_cache;
}

const RichTextLocale& ToolContext::get_rich_text_locale() const {
  return m_rich_text_locale;
}

void ToolContext::set_rich_text_locale(RichTextLocale locale) {
  m_rich_text_locale = locale;
}

const RichTextFaceFinder& ToolContext::get_rich_text_face_finder() const {
  return m_rich_text_face_finder;
}

void ToolContext::set_rich_text_face_finder(RichTextFaceFinder finder) {
  m_rich_text_face_finder = std::move(finder);
}

const RichTextEncoder& ToolContext::get_rich_text_encoder() const {
  return m_rich_text_encoder;
}

void ToolContext::set_rich_text_encoder(RichTextEncoder encoder) {
  m_rich_text_encoder = std::move(encoder);
}

const Matrix& ToolContext::get_view() const {
  return m_view;
}

double ToolContext::get_scale() const {
  return m_scale;
}

Size ToolContext::get_size() const {
  return m_size;
}

void ToolContext::set_view(const Matrix& view, double scale, Size size) {
  if(auto inverse = invert(view)) {
    m_view = view;
    m_inverse = *inverse;
  }
  m_scale = scale;
  m_size = size;
  update_titles();
}

double ToolContext::get_zoom() const {
  return std::sqrt(std::abs(m_view.get_determinant()));
}

Point ToolContext::to_document(Point point) const {
  return m_inverse.map(point);
}

Point ToolContext::to_view(Point point) const {
  return m_view.map(point);
}

void ToolContext::set_scheduler(Scheduler scheduler) {
  m_scheduler = std::move(scheduler);
}

void ToolContext::schedule(
    int milliseconds, std::function<void ()> task) const {
  if(m_scheduler) {
    m_scheduler(milliseconds, std::move(task));
  }
}

const std::vector<NodeId>& ToolContext::get_floating() const {
  return m_floating;
}

void ToolContext::set_floating(std::vector<NodeId> ids) {
  m_floating = std::move(ids);
}

void ToolContext::set_navigator(ViewNavigator navigator) {
  m_navigator = std::move(navigator);
}

void ToolContext::zoom(double factor, Point center) {
  if(m_navigator.m_zoom) {
    m_navigator.m_zoom(factor, center);
    return;
  }
  set_view(make_translation(center.m_x, center.m_y) *
    make_scale(factor, factor) *
    make_translation(-center.m_x, -center.m_y) * m_view, m_scale, m_size);
}

void ToolContext::zoom_to(const Rect& region) {
  if(m_navigator.m_zoom_to) {
    m_navigator.m_zoom_to(region);
    return;
  }
  if(!(region.m_width > 0) || !(region.m_height > 0) ||
      !(m_size.m_width > 0) || !(m_size.m_height > 0)) {
    return;
  }
  auto zoom = std::min(m_size.m_width / region.m_width,
    m_size.m_height / region.m_height);
  auto center = region.get_center();
  set_view(make_translation(m_size.m_width / 2 - zoom * center.m_x,
    m_size.m_height / 2 - zoom * center.m_y) * make_scale(zoom, zoom),
    m_scale, m_size);
}

void ToolContext::pan(Point delta) {
  if(m_navigator.m_pan) {
    m_navigator.m_pan(delta);
    return;
  }
  set_view(make_translation(delta.m_x, delta.m_y) * m_view, m_scale, m_size);
}

void ToolContext::request_tool(std::string name) {
  m_tool_request = std::move(name);
}

std::optional<std::string> ToolContext::take_tool_request() {
  return std::exchange(m_tool_request, std::nullopt);
}

void ToolContext::pass_event() {
  m_is_event_passed = true;
}

bool ToolContext::take_passed_event() {
  return std::exchange(m_is_event_passed, false);
}

void ToolContext::hand_anchors(
    const NodeId& node, std::vector<AnchorIndex> anchors) {
  m_handed_path = node;
  m_handed_anchors = std::move(anchors);
}

std::vector<AnchorIndex> ToolContext::take_anchors(const NodeId& node) {
  auto anchors = std::vector<AnchorIndex>();
  if(m_handed_path == node) {
    anchors = std::move(m_handed_anchors);
  }
  m_handed_path = NodeId();
  m_handed_anchors.clear();
  return anchors;
}

bool ToolContext::cancel_editing() {
  auto& editor = get_editor();
  auto& edit = editor.get_context();
  if(!edit.get_container().is_nil()) {
    auto container = edit.get_container();
    if(auto node = get_document().find(container); node &&
        is_shown_as_repeat_grid(get_document(), node->m_parent)) {
      container = node->m_parent;
    }
    edit.exit();
    editor.get_selection().select(container);
    return true;
  }
  if(!editor.get_selection().is_empty()) {
    editor.get_selection().clear();
    edit.set_artboard(NodeId());
    return true;
  }
  request_tool("select");
  return false;
}

void ToolContext::update_titles() {
  m_titles->lay_out(get_document(), m_view, m_size);
}

std::uint64_t ToolContext::get_revision() const {
  return m_revision;
}

const GuideSettings& ToolContext::get_guide_settings() const {
  return m_guide_settings;
}

void ToolContext::set_guide_settings(GuideSettings settings) {
  m_guide_settings = settings;
}

const GridSettings& ToolContext::get_grid_settings() const {
  return m_grid_settings;
}

void ToolContext::set_grid_settings(GridSettings settings) {
  m_grid_settings = settings;
}

const std::optional<GuideReference>& ToolContext::get_dragged_guide() const {
  return m_dragged_guide;
}

void ToolContext::set_dragged_guide(std::optional<GuideReference> guide) {
  m_dragged_guide = std::move(guide);
}

const std::optional<PaddingSide>& ToolContext::get_focused_padding() const {
  return m_focused_padding;
}

void ToolContext::set_focused_padding(std::optional<PaddingSide> side) {
  m_focused_padding = side;
}

bool ToolContext::is_padding_hint_enabled() const {
  return m_is_padding_hint_enabled;
}

void ToolContext::set_padding_hint_enabled(bool is_enabled) {
  m_is_padding_hint_enabled = is_enabled;
}

void ToolContext::set_padding_hint_handler(std::function<void ()> handler) {
  m_padding_hint_handler = std::move(handler);
}

void ToolContext::dismiss_padding_hint() {
  if(!m_is_padding_hint_enabled) {
    return;
  }
  m_is_padding_hint_enabled = false;
  if(m_padding_hint_handler) {
    m_padding_hint_handler();
  }
}

bool ToolContext::is_zooming() const {
  return m_is_zooming;
}

void ToolContext::set_zooming(bool is_zooming) {
  m_is_zooming = is_zooming;
}
