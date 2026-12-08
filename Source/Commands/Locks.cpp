#include <unordered_map>
#include "Rellu/Commands/Locks.hpp"

using namespace Rellu;

bool Rellu::is_locked_node(const Document& document, const NodeId& id) {
  auto node = document.find(id);
  return node &&
    (node->m_header.m_is_locked || has_locked_container(document, id));
}

bool Rellu::has_locked_container(const Document& document, const NodeId& id) {
  auto node = document.find(id);
  while(node && !node->m_parent.is_nil()) {
    node = document.find(node->m_parent);
    if(node && node->m_header.m_is_locked) {
      return true;
    }
  }
  return false;
}

std::vector<NodeId> Rellu::get_editable(
    const Document& document, const std::vector<NodeId>& nodes) {
  auto containers = std::unordered_map<NodeId, bool>();
  auto is_locked_container = [&] (this const auto& self, const NodeId& id) {
    if(id.is_nil()) {
      return false;
    }
    if(auto entry = containers.find(id); entry != containers.end()) {
      return entry->second;
    }
    auto node = document.find(id);
    auto is_locked =
      node && (node->m_header.m_is_locked || self(node->m_parent));
    containers.emplace(id, is_locked);
    return is_locked;
  };
  auto editable = std::vector<NodeId>();
  editable.reserve(nodes.size());
  for(auto& id : nodes) {
    if(auto node = document.find(id); node && !node->m_header.m_is_locked &&
        !is_locked_container(node->m_parent)) {
      editable.push_back(id);
    }
  }
  return editable;
}
