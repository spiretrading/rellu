#include <algorithm>
#include <map>
#include <utility>
#include "Rellu/Model/MaskLayers.hpp"
#include "Rellu/Model/Node.hpp"

using namespace Rellu;

MaskLayers::MaskLayers(std::vector<Node> nodes) {
  if(!nodes.empty()) {
    m_nodes =
      std::make_shared<const std::vector<Node>>(std::move(nodes));
  }
}

bool MaskLayers::is_empty() const {
  return !m_nodes;
}

const std::vector<Node>& MaskLayers::get_nodes() const {
  static const auto EMPTY = std::vector<Node>();
  if(m_nodes) {
    return *m_nodes;
  }
  return EMPTY;
}

bool MaskLayers::operator ==(const MaskLayers& layers) const {
  return m_nodes == layers.m_nodes || get_nodes() == layers.get_nodes();
}

std::vector<NodeId> Rellu::get_ids(const MaskLayers& layers) {
  auto ids = std::vector<NodeId>();
  for(auto& node : layers.get_nodes()) {
    ids.push_back(node.get_id());
    if(auto group = node.get_group(); group && group->m_mask) {
      for(auto& shape : group->m_mask->m_shapes) {
        ids.push_back(shape.m_id);
        auto nested = get_ids(shape.m_layers);
        ids.insert(ids.end(), nested.begin(), nested.end());
      }
    }
  }
  return ids;
}

MaskLayers Rellu::renew_ids(const MaskLayers& layers,
    std::unordered_map<NodeId, NodeId>& mapping) {
  if(layers.is_empty()) {
    return layers;
  }
  auto nodes = layers.get_nodes();
  for(auto& node : nodes) {
    if(!mapping.contains(node.get_id())) {
      mapping.emplace(node.get_id(), generate_node_id());
    }
  }
  for(auto& node : nodes) {
    node.m_header.m_id = mapping.at(node.get_id());
    if(!node.m_parent.is_nil()) {
      node.m_parent = mapping.at(node.m_parent);
    }
    for(auto& child : node.m_children) {
      child = mapping.at(child);
    }
    auto group = std::get_if<Group>(&node.m_payload);
    if(!group) {
      continue;
    }
    if(group->m_stack) {
      auto spacing = std::map<NodeId, double>();
      for(auto& entry : group->m_stack->m_spacing) {
        auto child = mapping.find(entry.first);
        spacing.emplace(
          child == mapping.end() ? entry.first : child->second, entry.second);
      }
      group->m_stack->m_spacing = std::move(spacing);
    }
    if(group->m_mask) {
      for(auto& shape : group->m_mask->m_shapes) {
        if(!shape.m_id.is_nil()) {
          auto id = mapping.emplace(shape.m_id, NodeId());
          if(id.second) {
            id.first->second = generate_node_id();
          }
          shape.m_id = id.first->second;
        }
        shape.m_layers = renew_ids(shape.m_layers, mapping);
      }
    }
  }
  return MaskLayers(std::move(nodes));
}
