#include <variant>
#include "Rellu/Commands/Bounds.hpp"
#include "Rellu/Commands/Locks.hpp"
#include "Rellu/Tools/FileDrops.hpp"

using namespace Rellu;

namespace {
  constexpr auto MAXIMUM_DEPTH = 256;

  bool is_editable(const Document& document, const NodeId& id) {
    auto node = document.find(id);
    return node && node->m_header.m_is_visible &&
      !is_locked_node(document, id) && !has_locked_container(document, id);
  }

  bool is_compound(const Node& node) {
    auto shape = node.get_shape();
    return shape && std::holds_alternative<CompoundShape>(shape->m_geometry);
  }
}

NodeId Rellu::find_file_drop_target(
    const ToolContext& context, FileDropKind kind, Point position) {
  auto& document = context.get_document();
  auto hit = context.get_hit_tester().hit(context.to_document(position), 0);
  auto node = document.find(hit);
  if(!node || !is_editable(document, hit)) {
    return NodeId();
  }
  if(kind == FileDropKind::TEXT) {
    if(node->get_text()) {
      return hit;
    }
    return NodeId();
  }
  auto outermost = NodeId();
  auto current = node->m_parent;
  for(auto depth = 0; depth != MAXIMUM_DEPTH && !current.is_nil(); ++depth) {
    auto parent = document.find(current);
    if(!parent) {
      break;
    }
    if(is_compound(*parent)) {
      outermost = current;
    }
    current = parent->m_parent;
  }
  if(!outermost.is_nil()) {
    hit = outermost;
    node = &document.get(hit);
  }
  auto shape = node->get_shape();
  if(!shape || std::holds_alternative<LineShape>(shape->m_geometry) ||
      !node->m_children.empty() && !is_compound(*node)) {
    return NodeId();
  }
  auto bounds = get_world_bounds(document, hit, BoundsType::GEOMETRY);
  if(!bounds || bounds->m_width < 1e-9 || bounds->m_height < 1e-9) {
    return NodeId();
  }
  return hit;
}

NodeId Rellu::find_file_drop_artboard(
    const ToolContext& context, Point position) {
  auto& document = context.get_document();
  auto point = context.to_document(position);
  auto& canvas = document.get_canvas();
  for(auto i = canvas.rbegin(); i != canvas.rend(); ++i) {
    auto node = document.find(*i);
    if(node && node->m_header.m_is_visible && node->get_artboard() &&
        node->get_artboard()->m_frame.contains(point)) {
      return *i;
    }
  }
  return NodeId();
}
