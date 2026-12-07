#include <stdexcept>
#include <utility>
#include "Rellu/Commands/ScrollGroupCommands.hpp"

using namespace Rellu;

namespace {
  bool is_horizontal(ScrollDirection direction) {
    return direction != ScrollDirection::VERTICAL;
  }

  bool is_vertical(ScrollDirection direction) {
    return direction != ScrollDirection::HORIZONTAL;
  }
}

bool Rellu::is_scroll_group(const Document& document, const NodeId& id) {
  auto node = document.find(id);
  return node && node->get_group() && node->get_group()->m_scroll_group;
}

SetScrollViewportCommand::SetScrollViewportCommand(
  const NodeId& group, const Rect& viewport) noexcept
  : m_group(group),
    m_viewport(viewport) {}

std::string SetScrollViewportCommand::get_label() const {
  return "Resize Scroll Group";
}

void SetScrollViewportCommand::apply(
    const Document& document, Transaction& transaction) {
  if(!is_scroll_group(document, m_group)) {
    throw std::invalid_argument("The node is not a scroll group.");
  }
  auto group = *document.get(m_group).get_group();
  auto& scroll = *group.m_scroll_group;
  if(is_horizontal(scroll.m_direction)) {
    scroll.m_offset.m_x = m_viewport.m_x;
    scroll.m_viewport.m_width = m_viewport.m_width;
  }
  if(is_vertical(scroll.m_direction)) {
    scroll.m_offset.m_y = m_viewport.m_y;
    scroll.m_viewport.m_height = m_viewport.m_height;
  }
  if(group != *document.get(m_group).get_group()) {
    transaction.replace_payload(m_group, std::move(group));
  }
}
